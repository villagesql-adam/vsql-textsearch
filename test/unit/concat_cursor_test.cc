/* Copyright (c) 2026 VillageSQL Contributors
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, see <https://www.gnu.org/licenses/>.
 */

#include "scoring/concat_cursor.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <random>
#include <vector>

#include "scoring/memory_postings.h"
#include "scoring/top_k.h"

namespace vts::scoring {
namespace {

std::vector<Posting> random_postings(std::mt19937 &rng, size_t n) {
  std::vector<Posting> out;
  DocId doc = 0;
  for (size_t i = 0; i < n; i++) {
    doc += 1 + rng() % 5;
    out.push_back(Posting{doc, 1 + static_cast<uint32_t>(rng() % 20),
                          static_cast<uint8_t>(rng() % 60)});
  }
  return out;
}

// The postings split into consecutive document ranges, some empty, each
// with its own block size.
std::vector<std::unique_ptr<MemoryPostings>> split(
    std::mt19937 &rng, const std::vector<Posting> &postings) {
  std::vector<std::unique_ptr<MemoryPostings>> parts;
  size_t at = 0;
  while (at < postings.size()) {
    const size_t n = std::min(postings.size() - at, size_t{rng() % 300});
    std::vector<Posting> part(postings.begin() + at,
                              postings.begin() + at + n);
    parts.push_back(
        std::make_unique<MemoryPostings>(std::move(part), 1 + rng() % 64));
    at += n;
  }
  return parts;
}

std::unique_ptr<PostingCursor> concat(
    const std::vector<std::unique_ptr<MemoryPostings>> &parts) {
  std::vector<std::unique_ptr<PostingCursor>> cursors;
  for (const auto &p : parts) cursors.push_back(p->cursor());
  return std::make_unique<ConcatCursor>(std::move(cursors));
}

TEST(ConcatCursorTest, IteratesLikeOneList) {
  std::mt19937 rng(3);
  for (int round = 0; round < 50; round++) {
    const auto postings = random_postings(rng, rng() % 2000);
    const auto parts = split(rng, postings);
    auto c = concat(parts);
    uint32_t max_tf = 0;
    uint8_t min_norm = 255;
    for (const Posting &p : postings) {
      ASSERT_EQ(c->doc(), p.doc);
      EXPECT_EQ(c->tf(), p.tf);
      EXPECT_EQ(c->norm(), p.norm);
      max_tf = std::max(max_tf, p.tf);
      min_norm = std::min(min_norm, p.norm);
      c->next();
    }
    EXPECT_EQ(c->doc(), kNoMoreDocs);
    EXPECT_EQ(c->max_tf(), max_tf);
    EXPECT_EQ(c->min_norm(), min_norm);
  }
}

TEST(ConcatCursorTest, AdvanceAndBlockInfo) {
  std::mt19937 rng(4);
  for (int round = 0; round < 50; round++) {
    const auto postings = random_postings(rng, 1 + rng() % 3000);
    const auto parts = split(rng, postings);
    auto c = concat(parts);
    DocId target = 0;
    while (true) {
      target += 1 + rng() % 100;
      auto it = std::lower_bound(
          postings.begin(), postings.end(), target,
          [](const Posting &p, DocId t) { return p.doc < t; });
      PostingCursor::BlockInfo block;
      const bool has_block = c->block_info(target, &block);
      ASSERT_EQ(has_block, it != postings.end());
      c->advance(target);
      if (it == postings.end()) {
        EXPECT_EQ(c->doc(), kNoMoreDocs);
        break;
      }
      ASSERT_EQ(c->doc(), it->doc);
      EXPECT_GE(block.last_doc, it->doc);
      EXPECT_GE(block.max_tf, it->tf);
      EXPECT_LE(block.min_norm, it->norm);
    }
  }
}

TEST(ConcatCursorTest, NoPartsAndEmptyParts) {
  ConcatCursor none({});
  EXPECT_EQ(none.doc(), kNoMoreDocs);
  PostingCursor::BlockInfo block;
  EXPECT_FALSE(none.block_info(0, &block));
  none.next();
  none.advance(10);
  EXPECT_EQ(none.doc(), kNoMoreDocs);

  MemoryPostings empty({});
  MemoryPostings one({Posting{7, 2, 3}});
  std::vector<std::unique_ptr<PostingCursor>> cursors;
  cursors.push_back(empty.cursor());
  cursors.push_back(one.cursor());
  cursors.push_back(empty.cursor());
  ConcatCursor c(std::move(cursors));
  EXPECT_EQ(c.doc(), 7u);
  c.next();
  EXPECT_EQ(c.doc(), kNoMoreDocs);
}

// Block-Max WAND over split lists returns what it returns over whole ones.
TEST(ConcatCursorTest, TopKMatchesUnsplitPostings) {
  std::mt19937 rng(5);
  for (int round = 0; round < 100; round++) {
    const size_t n_terms = 1 + rng() % 4;
    std::vector<std::vector<Posting>> lists;
    std::vector<TermScorer> scorers;
    for (size_t t = 0; t < n_terms; t++) {
      lists.push_back(random_postings(rng, 1 + rng() % 2000));
      scorers.emplace_back(Bm25Params{}, CollectionStats{20000, 400000},
                           lists.back().size());
    }
    std::vector<std::unique_ptr<MemoryPostings>> whole;
    std::vector<std::vector<std::unique_ptr<MemoryPostings>>> pieces;
    std::vector<std::unique_ptr<PostingCursor>> owners;
    std::vector<ScoringTerm> a;
    std::vector<ScoringTerm> b;
    for (size_t t = 0; t < n_terms; t++) {
      whole.push_back(std::make_unique<MemoryPostings>(lists[t]));
      owners.push_back(whole.back()->cursor());
      a.push_back(ScoringTerm{owners.back().get(), &scorers[t]});
      pieces.push_back(split(rng, lists[t]));
      owners.push_back(concat(pieces.back()));
      b.push_back(ScoringTerm{owners.back().get(), &scorers[t]});
    }
    const size_t k = 1 + rng() % 40;
    ASSERT_EQ(top_k_block_max_wand(b, k), top_k_exhaustive(a, k))
        << "round " << round;
  }
}

}  // namespace
}  // namespace vts::scoring

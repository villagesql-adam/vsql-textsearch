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

#include "scoring/top_k.h"

#include <gtest/gtest.h>

#include <memory>
#include <ostream>
#include <random>
#include <vector>

#include "scoring/memory_postings.h"

namespace vts::scoring {

void PrintTo(const ScoredDoc &d, std::ostream *os) {
  *os << "{" << d.doc << ", " << d.score << "}";
}

namespace {

// A small collection held in memory: per-document norms, per-term postings
// and scorers.
struct Collection {
  std::vector<std::unique_ptr<MemoryPostings>> lists;
  std::vector<TermScorer> scorers;

  // Fresh cursors for one run; keep the returned owners alive while running.
  std::vector<ScoringTerm> terms(
      std::vector<std::unique_ptr<PostingCursor>> *owners) const {
    std::vector<ScoringTerm> out;
    for (size_t i = 0; i < lists.size(); i++) {
      owners->push_back(lists[i]->cursor());
      out.push_back(ScoringTerm{owners->back().get(), &scorers[i]});
    }
    return out;
  }
};

// docs: number of documents (ids spread out over 0..4*docs); densities: the
// share of documents each term occurs in.
Collection random_collection(std::mt19937 &rng, size_t docs,
                             const std::vector<double> &densities,
                             size_t block_size) {
  std::vector<DocId> ids;
  std::vector<uint8_t> norms;
  uint64_t total_length = 0;
  DocId id = 0;
  for (size_t i = 0; i < docs; i++) {
    id += 1 + rng() % 4;
    ids.push_back(id);
    const uint32_t length = 1 + rng() % 300;
    norms.push_back(encode_length(length));
    total_length += decode_length(norms.back());
  }

  Collection c;
  std::uniform_real_distribution<double> unit(0.0, 1.0);
  for (double density : densities) {
    std::vector<Posting> postings;
    for (size_t i = 0; i < docs; i++) {
      if (unit(rng) >= density) continue;
      // Mostly small frequencies, sometimes large ones.
      const uint32_t tf = unit(rng) < 0.9 ? 1 + rng() % 3 : 1 + rng() % 40;
      postings.push_back(Posting{ids[i], tf, norms[i]});
    }
    const uint64_t doc_freq = postings.size();
    c.lists.push_back(
        std::make_unique<MemoryPostings>(std::move(postings), block_size));
    c.scorers.emplace_back(Bm25Params{},
                           CollectionStats{docs, total_length}, doc_freq);
  }
  return c;
}

std::vector<ScoredDoc> run_wand(const Collection &c, size_t k,
                                const DocFilter &accept = {},
                                TopKStats *stats = nullptr) {
  std::vector<std::unique_ptr<PostingCursor>> owners;
  return top_k_block_max_wand(c.terms(&owners), k, accept, stats);
}

std::vector<ScoredDoc> run_exhaustive(const Collection &c, size_t k,
                                      const DocFilter &accept = {},
                                      TopKStats *stats = nullptr) {
  std::vector<std::unique_ptr<PostingCursor>> owners;
  return top_k_exhaustive(c.terms(&owners), k, accept, stats);
}

// Block-Max WAND must return exactly what scoring every document returns:
// the same documents, in the same order, with bit-identical scores.
TEST(TopKTest, BlockMaxWandMatchesExhaustiveOnRandomCollections) {
  std::mt19937 rng(2026);
  const std::vector<double> density_choices = {0.001, 0.01, 0.05, 0.2, 0.5,
                                               0.9,   1.0};
  const std::vector<size_t> block_sizes = {1, 2, 3, 8, 128};
  for (int round = 0; round < 400; round++) {
    const size_t docs = 1 + rng() % 3000;
    std::vector<double> densities(1 + rng() % 6);
    for (double &d : densities) d = density_choices[rng() % density_choices.size()];
    const size_t block_size = block_sizes[rng() % block_sizes.size()];
    const Collection c = random_collection(rng, docs, densities, block_size);

    for (size_t k : {size_t{1}, size_t{2}, size_t{10}, size_t{100}, docs + 5}) {
      const auto expected = run_exhaustive(c, k);
      ASSERT_EQ(run_wand(c, k), expected)
          << "round " << round << " docs " << docs << " terms "
          << densities.size() << " block " << block_size << " k " << k;
    }
  }
}

TEST(TopKTest, FilterIsAppliedBeforeRanking) {
  std::mt19937 rng(99);
  const DocFilter accept = [](DocId d, DocLocation) { return d % 3 != 0; };
  for (int round = 0; round < 100; round++) {
    const Collection c =
        random_collection(rng, 500 + rng() % 1500, {0.02, 0.3, 0.8}, 16);
    const auto expected = run_exhaustive(c, 20, accept);
    for (const ScoredDoc &d : expected) ASSERT_NE(d.doc % 3, 0u);
    ASSERT_EQ(run_wand(c, 20, accept), expected) << "round " << round;
  }
}

TEST(TopKTest, EqualScoresResolveBySmallerDoc) {
  // One term, every document identical: all scores tie.
  std::vector<Posting> postings;
  for (DocId d = 50; d > 0; d--) postings.insert(postings.begin(), {d, 2, 10});
  Collection c;
  c.lists.push_back(std::make_unique<MemoryPostings>(std::move(postings), 4));
  c.scorers.emplace_back(Bm25Params{}, CollectionStats{50, 500}, 50);
  for (const auto &result : {run_wand(c, 3), run_exhaustive(c, 3)}) {
    ASSERT_EQ(result.size(), 3u);
    EXPECT_EQ(result[0].doc, 1u);
    EXPECT_EQ(result[1].doc, 2u);
    EXPECT_EQ(result[2].doc, 3u);
  }
}

TEST(TopKTest, EdgeCases) {
  Collection none;
  EXPECT_TRUE(run_wand(none, 10).empty());
  EXPECT_TRUE(run_exhaustive(none, 10).empty());

  Collection empty_list;
  empty_list.lists.push_back(std::make_unique<MemoryPostings>(std::vector<Posting>{}));
  empty_list.scorers.emplace_back(Bm25Params{}, CollectionStats{10, 100}, 0);
  EXPECT_TRUE(run_wand(empty_list, 10).empty());

  std::mt19937 rng(5);
  const Collection c = random_collection(rng, 100, {0.5}, 8);
  EXPECT_TRUE(run_wand(c, 0).empty());
  EXPECT_TRUE(run_exhaustive(c, 0).empty());
  // Fewer matches than k: all of them, sorted.
  const auto all = run_wand(c, 1000);
  EXPECT_EQ(all.size(), c.lists[0]->size());
  for (size_t i = 1; i < all.size(); i++) {
    EXPECT_GE(all[i - 1].score, all[i].score);
  }
}

// A rare term and a very common one: once the top 10 is full, a document
// with only the common term cannot compete, so WAND only scores documents
// with the rare term.
TEST(TopKTest, BlockMaxWandSkipsMostDocuments) {
  std::mt19937 rng(42);
  const Collection c = random_collection(rng, 200000, {0.01, 0.9}, 128);
  TopKStats wand;
  TopKStats exhaustive;
  ASSERT_EQ(run_wand(c, 10, {}, &wand), run_exhaustive(c, 10, {}, &exhaustive));
  EXPECT_LT(wand.docs_scored * 5, exhaustive.docs_scored)
      << "scored " << wand.docs_scored << " of " << exhaustive.docs_scored;
}

// High scores first, then blocks whose best score cannot reach the top 10:
// those blocks are skipped whole, without scoring their documents.
TEST(TopKTest, BlockBoundsSkipWholeBlocks) {
  std::vector<Posting> postings;
  for (DocId d = 1; d <= 10000; d++) {
    postings.push_back(Posting{d, d <= 64 ? 40u : 1u, 10});
  }
  Collection c;
  c.lists.push_back(std::make_unique<MemoryPostings>(std::move(postings), 64));
  c.scorers.emplace_back(Bm25Params{}, CollectionStats{20000, 200000}, 10000);
  TopKStats wand;
  const auto result = run_wand(c, 10, {}, &wand);
  ASSERT_EQ(result, run_exhaustive(c, 10));
  EXPECT_EQ(result.front().doc, 1u);
  EXPECT_GT(wand.blocks_skipped, 0u);
  EXPECT_LE(wand.docs_scored, 64u + 1u)
      << "scored " << wand.docs_scored << " of 10000";
}

// The pivot moves through a block in many steps, so most block bounds reuse
// the cursor's last block instead of looking it up again.
TEST(TopKTest, BlockBoundsReuseTheCursorsBlock) {
  std::mt19937 rng(7);
  const Collection c = random_collection(rng, 200000, {0.01, 0.2, 0.9}, 128);
  for (size_t k : {10, 100, 1000}) {
    TopKStats wand;
    ASSERT_EQ(run_wand(c, k, {}, &wand), run_exhaustive(c, k)) << "k " << k;
    EXPECT_LT(wand.block_lookups * 4, wand.block_bounds)
        << "k " << k << ": " << wand.block_lookups << " lookups for "
        << wand.block_bounds << " bounds";
  }
}

}  // namespace
}  // namespace vts::scoring

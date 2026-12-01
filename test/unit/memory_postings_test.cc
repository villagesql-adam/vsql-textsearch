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

#include "scoring/memory_postings.h"

#include <gtest/gtest.h>

#include <stdexcept>
#include <vector>

namespace vts::scoring {
namespace {

// Docs 10, 20, ..., 100 with tf = doc / 10 and norm = 100 - doc / 10, in
// blocks of three: [10 20 30] [40 50 60] [70 80 90] [100].
MemoryPostings make_list() {
  std::vector<Posting> postings;
  for (DocId doc = 10; doc <= 100; doc += 10) {
    postings.push_back(Posting{doc, static_cast<uint32_t>(doc / 10),
                               static_cast<uint8_t>(100 - doc / 10)});
  }
  return MemoryPostings(std::move(postings), 3);
}

TEST(MemoryPostingsTest, IteratesInOrder) {
  const MemoryPostings list = make_list();
  auto c = list.cursor();
  std::vector<DocId> docs;
  for (; c->doc() != kNoMoreDocs; c->next()) {
    EXPECT_EQ(c->tf(), c->doc() / 10);
    EXPECT_EQ(c->norm(), 100 - c->doc() / 10);
    docs.push_back(c->doc());
  }
  EXPECT_EQ(docs, (std::vector<DocId>{10, 20, 30, 40, 50, 60, 70, 80, 90, 100}));
  c->next();  // past the end stays at the end
  EXPECT_EQ(c->doc(), kNoMoreDocs);
}

TEST(MemoryPostingsTest, Advance) {
  const MemoryPostings list = make_list();
  auto c = list.cursor();
  c->advance(35);
  EXPECT_EQ(c->doc(), 40u);
  c->advance(40);  // already there
  EXPECT_EQ(c->doc(), 40u);
  c->advance(5);  // never moves back
  EXPECT_EQ(c->doc(), 40u);
  c->advance(100);
  EXPECT_EQ(c->doc(), 100u);
  c->advance(101);
  EXPECT_EQ(c->doc(), kNoMoreDocs);
}

TEST(MemoryPostingsTest, BlockInfo) {
  const MemoryPostings list = make_list();
  auto c = list.cursor();
  PostingCursor::BlockInfo b{};
  ASSERT_TRUE(c->block_info(0, &b));
  EXPECT_EQ(b.last_doc, 30u);
  EXPECT_EQ(b.max_tf, 3u);
  EXPECT_EQ(b.min_norm, 97);
  ASSERT_TRUE(c->block_info(31, &b));  // first doc >= 31 is 40
  EXPECT_EQ(b.last_doc, 60u);
  ASSERT_TRUE(c->block_info(60, &b));
  EXPECT_EQ(b.last_doc, 60u);
  ASSERT_TRUE(c->block_info(95, &b));
  EXPECT_EQ(b.last_doc, 100u);
  EXPECT_EQ(b.max_tf, 10u);
  EXPECT_FALSE(c->block_info(101, &b));
  // block_info does not move the cursor.
  EXPECT_EQ(c->doc(), 10u);
}

TEST(MemoryPostingsTest, ListMaximums) {
  const MemoryPostings list = make_list();
  auto c = list.cursor();
  EXPECT_EQ(c->max_tf(), 10u);
  EXPECT_EQ(c->min_norm(), 90);
}

TEST(MemoryPostingsTest, EmptyList) {
  const MemoryPostings list({});
  auto c = list.cursor();
  EXPECT_EQ(c->doc(), kNoMoreDocs);
  PostingCursor::BlockInfo b{};
  EXPECT_FALSE(c->block_info(0, &b));
  EXPECT_EQ(list.size(), 0u);
}

TEST(MemoryPostingsTest, RejectsInvalidInput) {
  using P = std::vector<Posting>;
  EXPECT_THROW(MemoryPostings(P{{2, 1, 0}, {1, 1, 0}}), std::invalid_argument);
  EXPECT_THROW(MemoryPostings(P{{1, 1, 0}, {1, 1, 0}}), std::invalid_argument);
  EXPECT_THROW(MemoryPostings(P{{1, 0, 0}}), std::invalid_argument);
  EXPECT_THROW(MemoryPostings(P{{kNoMoreDocs, 1, 0}}), std::invalid_argument);
  EXPECT_THROW(MemoryPostings(P{{1, 1, 0}}, 0), std::invalid_argument);
}

}  // namespace
}  // namespace vts::scoring

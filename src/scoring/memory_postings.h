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

#ifndef VTS_SCORING_MEMORY_POSTINGS_H
#define VTS_SCORING_MEMORY_POSTINGS_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "scoring/posting_cursor.h"

namespace vts::scoring {

struct Posting {
  DocId doc;
  uint32_t tf;
  uint8_t norm;
};

// An immutable posting list held in memory, split into blocks of block_size
// postings. Used for tests and for postings that are not yet in a segment.
class MemoryPostings {
 public:
  static constexpr size_t kDefaultBlockSize = 128;

  // postings must be sorted by doc without duplicates, every tf >= 1, and no
  // doc may be kNoMoreDocs; throws std::invalid_argument otherwise.
  explicit MemoryPostings(std::vector<Posting> postings,
                          size_t block_size = kDefaultBlockSize);
  // With each posting's positions: positions[i] holds postings[i].tf
  // ascending positions. Throws std::invalid_argument if they do not.
  MemoryPostings(std::vector<Posting> postings,
                 std::vector<std::vector<uint32_t>> positions,
                 size_t block_size = kDefaultBlockSize);

  // A cursor positioned on the first posting. The cursor must not outlive
  // this object.
  std::unique_ptr<PostingCursor> cursor() const;

  size_t size() const { return postings_.size(); }

 private:
  friend class MemoryPostingCursor;

  std::vector<Posting> postings_;
  std::vector<std::vector<uint32_t>> positions_;  // empty: none
  std::vector<PostingCursor::BlockInfo> blocks_;
  uint32_t max_tf_ = 0;
  uint8_t min_norm_ = 255;
};

}  // namespace vts::scoring

#endif  // VTS_SCORING_MEMORY_POSTINGS_H

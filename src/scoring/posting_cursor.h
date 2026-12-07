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

#ifndef VTS_SCORING_POSTING_CURSOR_H
#define VTS_SCORING_POSTING_CURSOR_H

#include <cstdint>
#include <limits>
#include <vector>

namespace vts::scoring {

// A document number within whatever the index scores at once (a segment, or
// segments mapped into one id space). Smaller ids are visited first.
using DocId = uint64_t;
inline constexpr DocId kNoMoreDocs = std::numeric_limits<DocId>::max();

// Iterates one term's postings in ascending document order. This is the only
// view of postings the scoring layer has; the index layer implements it over
// its own storage.
// Where a cursor's current document is stored, for the layer that made the
// cursor: an owner it can recognise and the document's position there. A
// null owner means the cursor cannot tell, and the document must be looked
// up by id.
struct DocLocation {
  const void *owner = nullptr;
  uint32_t local = 0;
};

class PostingCursor {
 public:
  // Summary of one block of postings, for Block-Max WAND.
  struct BlockInfo {
    DocId last_doc;     // last document in the block
    uint32_t max_tf;    // highest term frequency in the block
    uint8_t min_norm;   // smallest length norm in the block
  };

  virtual ~PostingCursor() = default;

  // Current document, or kNoMoreDocs when exhausted.
  virtual DocId doc() const = 0;

  // Moves to the next document.
  virtual void next() = 0;

  // Moves to the first document >= target; does nothing if already there.
  virtual void advance(DocId target) = 0;

  // Term frequency and length norm of the current document.
  virtual uint32_t tf() const = 0;
  virtual uint8_t norm() const = 0;

  // The block holding the first document >= target, without moving the
  // cursor. Returns false if there is no such document.
  virtual bool block_info(DocId target, BlockInfo *out) const = 0;

  // Where the current document is stored; see DocLocation.
  virtual DocLocation location() const { return {}; }

  // The global id of doc, one of this cursor's ids. A PostingCursor's ids
  // are global.
  DocId global(DocId doc) const { return doc; }

  // Highest term frequency and smallest norm over the whole list.
  virtual uint32_t max_tf() const = 0;
  virtual uint8_t min_norm() const = 0;

  // Appends the term's positions in the current document, ascending, to
  // out. Returns false if this list carries no positions.
  virtual bool positions(std::vector<uint32_t> * /*out*/) { return false; }
};

}  // namespace vts::scoring

#endif  // VTS_SCORING_POSTING_CURSOR_H

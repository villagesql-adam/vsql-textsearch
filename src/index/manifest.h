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

#ifndef VTS_INDEX_MANIFEST_H
#define VTS_INDEX_MANIFEST_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "index/status.h"
#include "index/storage.h"
#include "scoring/posting_cursor.h"

namespace vts::index {

// Which blobs make up the index.
struct Manifest {
  struct SegmentEntry {
    BlobId blob = 0;
    scoring::DocId first = 0;  // smallest document id
    scoring::DocId last = 0;   // largest document id
    uint64_t docs = 0;         // documents, at most last - first + 1
    // 0 for a spilled segment; a merge of segments at level L is at L + 1.
    uint32_t level = 0;
    bool operator==(const SegmentEntry &) const = default;
  };

  // The memtable's record log. Its documents are numbered from
  // memtable_base, in log order.
  BlobId log = 0;
  scoring::DocId memtable_base = 0;
  // Ascending, with id ranges that do not overlap and end before
  // memtable_base.
  std::vector<SegmentEntry> segments;

  bool operator==(const Manifest &) const = default;
};

std::string encode_manifest(const Manifest &manifest);
Status decode_manifest(std::string_view bytes, Manifest *manifest);

}  // namespace vts::index

#endif  // VTS_INDEX_MANIFEST_H

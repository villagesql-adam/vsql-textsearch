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

// The memtable's document record: one version of one row.
//
//   offset 0   flags (1 byte; bit 0: dead)        rewritten in place
//   offset 1   inserting trx (8 bytes, LE)
//   offset 9   deleting trx (8 bytes, LE; 0: none) rewritten in place
//   offset 17  format version (1 byte)
//   then varints: length, pk size, pk bytes, term count, and per term (sorted,
//   distinct): size, bytes, tf, tf positions (first absolute, then deltas;
//   non-decreasing).

#ifndef VTS_INDEX_DOC_RECORD_H
#define VTS_INDEX_DOC_RECORD_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "index/status.h"
#include "index/trx_oracle.h"

namespace vts::index {

inline constexpr size_t kRecordFlagsOffset = 0;
inline constexpr size_t kRecordDelTrxOffset = 9;
inline constexpr uint8_t kRecordDead = 0x01;

struct RecordTerm {
  std::string term;
  std::vector<uint32_t> positions;  // tf = positions.size() >= 1
  bool operator==(const RecordTerm &) const = default;
};

struct DocRecord {
  bool dead = false;
  TrxId ins_trx = 0;
  TrxId del_trx = 0;
  uint32_t length = 0;  // number of terms the analyzer produced
  std::string pk;
  std::vector<RecordTerm> terms;
  bool operator==(const DocRecord &) const = default;
};

// terms must be sorted and distinct, each with at least one position.
std::string encode_doc_record(const DocRecord &record);
Status decode_doc_record(std::string_view bytes, DocRecord *record);

// Bytes to overwrite at kRecordFlagsOffset / kRecordDelTrxOffset.
std::string encode_record_flags(bool dead);
std::string encode_record_trx(TrxId trx);

}  // namespace vts::index

#endif  // VTS_INDEX_DOC_RECORD_H

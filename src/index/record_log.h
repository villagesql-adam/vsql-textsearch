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

#ifndef VTS_INDEX_RECORD_LOG_H
#define VTS_INDEX_RECORD_LOG_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "analysis/token.h"
#include "index/status.h"

namespace vts::index {

using RecordRef = uint64_t;

// Durable, append-only storage of variable-length records, where a fixed
// region of a record can be rewritten in place (flags and transaction ids).
// The VEF layer implements it as a chain of pages written in
// mini-transactions; each call is atomic and durable through redo.
class RecordLog {
 public:
  virtual ~RecordLog() = default;

  virtual Status append(std::string_view record, RecordRef *ref) = 0;

  // Replaces bytes.size() bytes of the record at offset; the region must lie
  // inside the record.
  virtual Status overwrite(RecordRef ref, size_t offset,
                           std::string_view bytes) = 0;

  // Copies the record at ref.
  virtual Status read(RecordRef ref, std::string *record) const = 0;

  // Calls visit for every record in append order.
  virtual Status for_each(
      analysis::FunctionRef<Status(RecordRef, std::string_view)> visit)
      const = 0;
};

// A RecordLog held in memory, for tests. Copying it simulates reopening the
// index on the same durable state.
class MemoryRecordLog final : public RecordLog {
 public:
  Status append(std::string_view record, RecordRef *ref) override;
  Status overwrite(RecordRef ref, size_t offset,
                   std::string_view bytes) override;
  Status read(RecordRef ref, std::string *record) const override;
  Status for_each(analysis::FunctionRef<Status(RecordRef, std::string_view)>
                      visit) const override;

  size_t size() const { return records_.size(); }

 private:
  std::vector<std::string> records_;
};

}  // namespace vts::index

#endif  // VTS_INDEX_RECORD_LOG_H

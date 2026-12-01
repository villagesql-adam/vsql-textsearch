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

#include "index/record_log.h"

namespace vts::index {

Status MemoryRecordLog::append(std::string_view record, RecordRef *ref) {
  *ref = records_.size();
  records_.emplace_back(record);
  return Status::ok();
}

Status MemoryRecordLog::overwrite(RecordRef ref, size_t offset,
                                  std::string_view bytes) {
  if (ref >= records_.size()) return Status::error("no such record");
  std::string &r = records_[ref];
  if (offset > r.size() || bytes.size() > r.size() - offset) {
    return Status::error("overwrite outside the record");
  }
  r.replace(offset, bytes.size(), bytes);
  return Status::ok();
}

Status MemoryRecordLog::read(RecordRef ref, std::string *record) const {
  if (ref >= records_.size()) return Status::error("no such record");
  *record = records_[ref];
  return Status::ok();
}

Status MemoryRecordLog::for_each(
    analysis::FunctionRef<Status(RecordRef, std::string_view)> visit) const {
  for (RecordRef ref = 0; ref < records_.size(); ref++) {
    Status s = visit(ref, records_[ref]);
    if (!s.is_ok()) return s;
  }
  return Status::ok();
}

}  // namespace vts::index

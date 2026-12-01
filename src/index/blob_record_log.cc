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

#include "index/blob_record_log.h"

#include <cstdint>
#include <limits>

#include "index/bytes.h"

namespace vts::index {
namespace {

constexpr size_t kFrameLen = 4;

Status corrupt(const char *what) {
  return Status::error(std::string("record log is corrupt: ") + what);
}

}  // namespace

Status BlobRecordLog::append(std::string_view record, RecordRef *ref) {
  if (record.empty() || record.size() > std::numeric_limits<uint32_t>::max()) {
    return Status::error("record log: bad record size");
  }
  uint64_t end;
  Status s = storage_->size(blob_, &end);
  if (!s.is_ok()) return s;
  std::string frame;
  frame.reserve(kFrameLen + record.size());
  bytes::put_u32(&frame, static_cast<uint32_t>(record.size()));
  frame.append(record);
  s = storage_->append(blob_, frame);
  if (!s.is_ok()) return s;
  *ref = end;
  return Status::ok();
}

Status BlobRecordLog::record_length(RecordRef ref, uint32_t *length) const {
  std::string frame;
  Status s = storage_->read(blob_, ref, kFrameLen, &frame);
  if (!s.is_ok()) return s;
  *length = bytes::get_u32(frame.data());
  if (*length == 0) return corrupt("empty record");
  return Status::ok();
}

Status BlobRecordLog::overwrite(RecordRef ref, size_t offset,
                                std::string_view bytes) {
  uint32_t length;
  Status s = record_length(ref, &length);
  if (!s.is_ok()) return s;
  if (offset > length || bytes.size() > length - offset) {
    return Status::error("record log: overwrite outside the record");
  }
  return storage_->overwrite(blob_, ref + kFrameLen + offset, bytes);
}

Status BlobRecordLog::read(RecordRef ref, std::string *record) const {
  uint32_t length;
  Status s = record_length(ref, &length);
  if (!s.is_ok()) return s;
  return storage_->read(blob_, ref + kFrameLen, length, record);
}

Status BlobRecordLog::for_each(
    analysis::FunctionRef<Status(RecordRef, std::string_view)> visit) const {
  uint64_t size;
  Status s = storage_->size(blob_, &size);
  if (!s.is_ok()) return s;
  // The memtable is bounded by the spill threshold: read it at once.
  std::string all;
  s = storage_->read(blob_, 0, size, &all);
  if (!s.is_ok()) return s;
  size_t at = 0;
  while (at < all.size()) {
    if (all.size() - at < kFrameLen) return corrupt("truncated length");
    const uint32_t length = bytes::get_u32(all.data() + at);
    if (length == 0 || all.size() - at - kFrameLen < length) {
      return corrupt("bad record length");
    }
    s = visit(at, std::string_view(all).substr(at + kFrameLen, length));
    if (!s.is_ok()) return s;
    at += kFrameLen + length;
  }
  return Status::ok();
}

}  // namespace vts::index

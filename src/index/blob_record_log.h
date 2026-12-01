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

#ifndef VTS_INDEX_BLOB_RECORD_LOG_H
#define VTS_INDEX_BLOB_RECORD_LOG_H

#include <string>
#include <string_view>

#include "index/record_log.h"
#include "index/storage.h"

namespace vts::index {

// A RecordLog in one storage blob: each record is a 4-byte little-endian
// length and the record. A RecordRef is the offset of the length. Each
// append is one Storage::append, so a crash leaves whole records only.
class BlobRecordLog final : public RecordLog {
 public:
  BlobRecordLog(Storage *storage, BlobId blob)
      : storage_(storage), blob_(blob) {}

  BlobId blob() const { return blob_; }

  Status append(std::string_view record, RecordRef *ref) override;
  Status overwrite(RecordRef ref, size_t offset,
                   std::string_view bytes) override;
  Status read(RecordRef ref, std::string *record) const override;
  Status for_each(analysis::FunctionRef<Status(RecordRef, std::string_view)>
                      visit) const override;

 private:
  Status record_length(RecordRef ref, uint32_t *length) const;

  Storage *storage_;
  BlobId blob_;
};

}  // namespace vts::index

#endif  // VTS_INDEX_BLOB_RECORD_LOG_H

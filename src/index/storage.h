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

// Durable storage of one index: blobs and a manifest.
//
// A blob is a byte string that grows by appending and can be read at any
// offset; a region inside it can be rewritten in place. The memtable's
// record log is one blob, and each segment is one. The manifest is a small
// record naming the blobs the index uses; replacing it is how a spill or a
// merge takes effect.
//
// Every call is atomic and durable on its own (the VEF layer runs each in
// mini-transactions). A sequence of calls is not: the index orders its calls
// so that a crash between any two leaves a manifest that describes a
// complete index, and drops the blobs the manifest does not name when it
// opens (see TextIndex::spill).

#ifndef VTS_INDEX_STORAGE_H
#define VTS_INDEX_STORAGE_H

#include <cstddef>
#include <cstdint>
#include <map>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <vector>

#include "index/status.h"

namespace vts::index {

using BlobId = uint64_t;

class Storage {
 public:
  virtual ~Storage() = default;

  virtual Status create_blob(BlobId *id) = 0;
  virtual Status drop_blob(BlobId id) = 0;
  virtual Status append(BlobId id, std::string_view bytes) = 0;
  // Replaces bytes.size() bytes at offset; the region must lie inside the
  // blob.
  virtual Status overwrite(BlobId id, uint64_t offset,
                           std::string_view bytes) = 0;
  // Copies length bytes at offset; the region must lie inside the blob.
  virtual Status read(BlobId id, uint64_t offset, size_t length,
                      std::string *out) const = 0;
  virtual Status size(BlobId id, uint64_t *size) const = 0;
  // Every blob that exists, in any order.
  virtual Status list_blobs(std::vector<BlobId> *blobs) const = 0;

  // The manifest; empty for a new index.
  virtual Status read_manifest(std::string *manifest) const = 0;
  virtual Status write_manifest(std::string_view manifest) = 0;
};

// Storage held in memory, for tests. Copying it simulates reopening the
// index on the same durable state, as after a restart or a crash.
class MemoryStorage final : public Storage {
 public:
  MemoryStorage() = default;
  MemoryStorage(const MemoryStorage &other);
  MemoryStorage &operator=(const MemoryStorage &other);

  Status create_blob(BlobId *id) override;
  Status drop_blob(BlobId id) override;
  Status append(BlobId id, std::string_view bytes) override;
  Status overwrite(BlobId id, uint64_t offset,
                   std::string_view bytes) override;
  Status read(BlobId id, uint64_t offset, size_t length,
              std::string *out) const override;
  Status size(BlobId id, uint64_t *size) const override;
  Status list_blobs(std::vector<BlobId> *blobs) const override;
  Status read_manifest(std::string *manifest) const override;
  Status write_manifest(std::string_view manifest) override;

  // Simulates a crash: after n more changes succeed, every change fails and
  // is not applied. A copy taken afterwards is the state the crash left.
  void crash_after(uint64_t n);
  // Number of blobs that exist.
  size_t blob_count() const;

 private:
  // False, with the change not applied, once the crash point is reached.
  bool may_change();

  mutable std::shared_mutex mutex_;
  std::map<BlobId, std::string> blobs_;
  BlobId next_id_ = 1;
  std::string manifest_;
  bool crash_armed_ = false;
  uint64_t changes_left_ = 0;
};

}  // namespace vts::index

#endif  // VTS_INDEX_STORAGE_H

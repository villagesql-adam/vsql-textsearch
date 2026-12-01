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

#include "index/storage.h"

#include <mutex>

namespace vts::index {
namespace {

Status crashed() { return Status::error("storage: simulated crash"); }
Status no_blob() { return Status::error("storage: no such blob"); }

}  // namespace

MemoryStorage::MemoryStorage(const MemoryStorage &other) { *this = other; }

MemoryStorage &MemoryStorage::operator=(const MemoryStorage &other) {
  if (this == &other) return *this;
  std::shared_lock theirs(other.mutex_);
  std::unique_lock mine(mutex_);
  blobs_ = other.blobs_;
  next_id_ = other.next_id_;
  manifest_ = other.manifest_;
  // A copy is the durable state: it has not crashed.
  crash_armed_ = false;
  changes_left_ = 0;
  return *this;
}

bool MemoryStorage::may_change() {
  if (!crash_armed_) return true;
  if (changes_left_ == 0) return false;
  changes_left_--;
  return true;
}

void MemoryStorage::crash_after(uint64_t n) {
  std::unique_lock lock(mutex_);
  crash_armed_ = true;
  changes_left_ = n;
}

size_t MemoryStorage::blob_count() const {
  std::shared_lock lock(mutex_);
  return blobs_.size();
}

Status MemoryStorage::create_blob(BlobId *id) {
  std::unique_lock lock(mutex_);
  if (!may_change()) return crashed();
  *id = next_id_++;
  blobs_[*id];
  return Status::ok();
}

Status MemoryStorage::drop_blob(BlobId id) {
  std::unique_lock lock(mutex_);
  if (!may_change()) return crashed();
  if (blobs_.erase(id) == 0) return no_blob();
  return Status::ok();
}

Status MemoryStorage::append(BlobId id, std::string_view bytes) {
  std::unique_lock lock(mutex_);
  if (!may_change()) return crashed();
  const auto it = blobs_.find(id);
  if (it == blobs_.end()) return no_blob();
  it->second.append(bytes);
  return Status::ok();
}

Status MemoryStorage::overwrite(BlobId id, uint64_t offset,
                                std::string_view bytes) {
  std::unique_lock lock(mutex_);
  const auto it = blobs_.find(id);
  if (it == blobs_.end()) return no_blob();
  std::string &blob = it->second;
  if (offset > blob.size() || bytes.size() > blob.size() - offset) {
    return Status::error("storage: overwrite outside the blob");
  }
  if (!may_change()) return crashed();
  blob.replace(offset, bytes.size(), bytes);
  return Status::ok();
}

Status MemoryStorage::read(BlobId id, uint64_t offset, size_t length,
                           std::string *out) const {
  std::shared_lock lock(mutex_);
  const auto it = blobs_.find(id);
  if (it == blobs_.end()) return no_blob();
  const std::string &blob = it->second;
  if (offset > blob.size() || length > blob.size() - offset) {
    return Status::error("storage: read outside the blob");
  }
  out->assign(blob, offset, length);
  return Status::ok();
}

Status MemoryStorage::size(BlobId id, uint64_t *size) const {
  std::shared_lock lock(mutex_);
  const auto it = blobs_.find(id);
  if (it == blobs_.end()) return no_blob();
  *size = it->second.size();
  return Status::ok();
}

Status MemoryStorage::list_blobs(std::vector<BlobId> *blobs) const {
  std::shared_lock lock(mutex_);
  blobs->clear();
  for (const auto &[id, bytes] : blobs_) blobs->push_back(id);
  return Status::ok();
}

Status MemoryStorage::read_manifest(std::string *manifest) const {
  std::shared_lock lock(mutex_);
  *manifest = manifest_;
  return Status::ok();
}

Status MemoryStorage::write_manifest(std::string_view manifest) {
  std::unique_lock lock(mutex_);
  if (!may_change()) return crashed();
  manifest_ = manifest;
  return Status::ok();
}

}  // namespace vts::index

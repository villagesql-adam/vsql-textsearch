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

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "index/blob_record_log.h"
#include "index/manifest.h"

namespace vts::index {
namespace {

void ok(const Status &s) { EXPECT_TRUE(s.is_ok()) << s.message(); }

std::string read_all(const Storage &storage, BlobId id) {
  uint64_t size = 0;
  ok(storage.size(id, &size));
  std::string out;
  ok(storage.read(id, 0, size, &out));
  return out;
}

TEST(MemoryStorageTest, BlobsAppendReadOverwriteDrop) {
  MemoryStorage storage;
  BlobId a, b;
  ok(storage.create_blob(&a));
  ok(storage.create_blob(&b));
  EXPECT_NE(a, b);
  ok(storage.append(a, "hello "));
  ok(storage.append(a, "world"));
  ok(storage.overwrite(a, 0, "J"));
  EXPECT_EQ(read_all(storage, a), "Jello world");
  EXPECT_EQ(read_all(storage, b), "");

  std::string part;
  ok(storage.read(a, 6, 5, &part));
  EXPECT_EQ(part, "world");
  EXPECT_FALSE(storage.read(a, 7, 5, &part).is_ok());
  EXPECT_FALSE(storage.overwrite(a, 10, "xy").is_ok());

  std::vector<BlobId> blobs;
  ok(storage.list_blobs(&blobs));
  std::sort(blobs.begin(), blobs.end());
  EXPECT_EQ(blobs, (std::vector<BlobId>{a, b}));
  ok(storage.drop_blob(a));
  EXPECT_FALSE(storage.drop_blob(a).is_ok());
  EXPECT_FALSE(storage.append(a, "x").is_ok());
  EXPECT_EQ(storage.blob_count(), 1u);

  // Ids are not reused.
  BlobId c;
  ok(storage.create_blob(&c));
  EXPECT_NE(c, a);
}

TEST(MemoryStorageTest, ManifestStartsEmpty) {
  MemoryStorage storage;
  std::string m = "x";
  ok(storage.read_manifest(&m));
  EXPECT_EQ(m, "");
  ok(storage.write_manifest("one"));
  ok(storage.write_manifest("two"));
  ok(storage.read_manifest(&m));
  EXPECT_EQ(m, "two");
}

TEST(MemoryStorageTest, CrashStopsChangesAfterTheGivenCount) {
  MemoryStorage storage;
  BlobId a;
  ok(storage.create_blob(&a));
  storage.crash_after(2);
  ok(storage.append(a, "1"));
  ok(storage.write_manifest("m"));
  EXPECT_FALSE(storage.append(a, "2").is_ok());
  EXPECT_FALSE(storage.write_manifest("lost").is_ok());
  BlobId b;
  EXPECT_FALSE(storage.create_blob(&b).is_ok());
  // Reads still work.
  EXPECT_EQ(read_all(storage, a), "1");

  // A copy is the durable state, and has not crashed.
  MemoryStorage after = storage;
  std::string m;
  ok(after.read_manifest(&m));
  EXPECT_EQ(m, "m");
  ok(after.append(a, "3"));
  EXPECT_EQ(read_all(after, a), "13");
  EXPECT_EQ(read_all(storage, a), "1");
}

TEST(BlobRecordLogTest, AppendOverwriteReadAndVisit) {
  MemoryStorage storage;
  BlobId blob;
  ok(storage.create_blob(&blob));
  BlobRecordLog log(&storage, blob);
  RecordRef a, b, c;
  ok(log.append("first", &a));
  ok(log.append("second", &b));
  ok(log.append(std::string(5000, 'x'), &c));
  ok(log.overwrite(a, 1, "IR"));
  ok(log.overwrite(b, 5, "D"));
  EXPECT_FALSE(log.overwrite(b, 5, "DD").is_ok());
  EXPECT_FALSE(log.append("", &c).is_ok());

  std::string record;
  ok(log.read(a, &record));
  EXPECT_EQ(record, "fIRst");
  ok(log.read(b, &record));
  EXPECT_EQ(record, "seconD");

  std::vector<std::pair<RecordRef, std::string>> seen;
  ok(log.for_each([&](RecordRef ref, std::string_view r) {
    seen.emplace_back(ref, std::string(r));
    return Status::ok();
  }));
  ASSERT_EQ(seen.size(), 3u);
  EXPECT_EQ(seen[0], std::make_pair(a, std::string("fIRst")));
  EXPECT_EQ(seen[1], std::make_pair(b, std::string("seconD")));
  EXPECT_EQ(seen[2].first, c);
  EXPECT_EQ(seen[2].second.size(), 5000u);

  // Another log on the same blob sees the same records.
  BlobRecordLog again(&storage, blob);
  ok(again.read(c, &record));
  EXPECT_EQ(record, std::string(5000, 'x'));
}

TEST(BlobRecordLogTest, RejectsATruncatedRecord) {
  MemoryStorage storage;
  BlobId blob;
  ok(storage.create_blob(&blob));
  BlobRecordLog log(&storage, blob);
  RecordRef ref;
  ok(log.append("whole", &ref));
  ok(storage.append(blob, std::string("\x09\0\0\0abc", 7)));
  const Status s = log.for_each(
      [](RecordRef, std::string_view) { return Status::ok(); });
  EXPECT_FALSE(s.is_ok());
}

TEST(ManifestTest, RoundTrips) {
  Manifest m;
  m.log = 7;
  m.memtable_base = (1u << 20) + 100;
  m.segments = {{3, 0, 9, 10, 1}, {9, 12, 12, 1, 0}, {12, 20, 1u << 20, 500, 3}};
  Manifest out;
  ok(decode_manifest(encode_manifest(m), &out));
  EXPECT_EQ(out, m);

  Manifest empty;
  empty.log = 1;
  ok(decode_manifest(encode_manifest(empty), &out));
  EXPECT_EQ(out, empty);
}

TEST(ManifestTest, RejectsCorruption) {
  Manifest m;
  m.log = 7;
  m.memtable_base = 30;
  m.segments = {{3, 0, 9, 10, 0}, {9, 10, 20, 5, 1}};
  const std::string good = encode_manifest(m);
  Manifest out;
  for (size_t n = 0; n < good.size(); n++) {
    EXPECT_FALSE(decode_manifest(good.substr(0, n), &out).is_ok()) << n;
  }
  EXPECT_FALSE(decode_manifest(good + "x", &out).is_ok());

  Manifest overlap = m;
  overlap.segments[1].first = 9;
  EXPECT_FALSE(decode_manifest(encode_manifest(overlap), &out).is_ok());
  Manifest too_many = m;
  too_many.segments[0].docs = 11;  // ids 0 .. 9 hold at most 10
  EXPECT_FALSE(decode_manifest(encode_manifest(too_many), &out).is_ok());
  Manifest empty_segment = m;
  empty_segment.segments[0].docs = 0;
  EXPECT_FALSE(decode_manifest(encode_manifest(empty_segment), &out).is_ok());
  Manifest into_memtable = m;
  into_memtable.memtable_base = 20;
  EXPECT_FALSE(decode_manifest(encode_manifest(into_memtable), &out).is_ok());
  Manifest reversed = m;
  reversed.segments[0].first = 10;
  EXPECT_FALSE(decode_manifest(encode_manifest(reversed), &out).is_ok());
}

}  // namespace
}  // namespace vts::index

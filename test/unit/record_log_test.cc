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

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

namespace vts::index {
namespace {

std::vector<std::pair<RecordRef, std::string>> contents(const RecordLog &log) {
  std::vector<std::pair<RecordRef, std::string>> out;
  const Status s = log.for_each([&](RecordRef ref, std::string_view bytes) {
    out.emplace_back(ref, std::string(bytes));
    return Status::ok();
  });
  EXPECT_TRUE(s.is_ok());
  return out;
}

TEST(MemoryRecordLogTest, AppendOverwriteAndVisitInOrder) {
  MemoryRecordLog log;
  RecordRef a, b, c;
  ASSERT_TRUE(log.append("first", &a).is_ok());
  ASSERT_TRUE(log.append("", &b).is_ok());
  ASSERT_TRUE(log.append("third", &c).is_ok());
  ASSERT_TRUE(log.overwrite(a, 1, "IR").is_ok());
  ASSERT_TRUE(log.overwrite(c, 4, "D").is_ok());
  ASSERT_TRUE(log.overwrite(b, 0, "").is_ok());

  using V = std::vector<std::pair<RecordRef, std::string>>;
  EXPECT_EQ(contents(log), (V{{a, "fIRst"}, {b, ""}, {c, "thirD"}}));
}

TEST(MemoryRecordLogTest, ReadReturnsTheCurrentRecord) {
  MemoryRecordLog log;
  RecordRef a, b;
  ASSERT_TRUE(log.append("first", &a).is_ok());
  ASSERT_TRUE(log.append("second", &b).is_ok());
  ASSERT_TRUE(log.overwrite(b, 0, "S").is_ok());
  std::string record;
  ASSERT_TRUE(log.read(a, &record).is_ok());
  EXPECT_EQ(record, "first");
  ASSERT_TRUE(log.read(b, &record).is_ok());
  EXPECT_EQ(record, "Second");
  EXPECT_FALSE(log.read(b + 1, &record).is_ok());
}

TEST(MemoryRecordLogTest, OverwriteMustStayInsideTheRecord) {
  MemoryRecordLog log;
  RecordRef a;
  ASSERT_TRUE(log.append("abc", &a).is_ok());
  EXPECT_FALSE(log.overwrite(a, 2, "xy").is_ok());
  EXPECT_FALSE(log.overwrite(a, 4, "").is_ok());
  EXPECT_FALSE(log.overwrite(a + 1, 0, "x").is_ok());
  EXPECT_TRUE(log.overwrite(a, 3, "").is_ok());
  EXPECT_EQ(contents(log)[0].second, "abc");
}

TEST(MemoryRecordLogTest, VisitStopsAtTheFirstError) {
  MemoryRecordLog log;
  RecordRef r;
  for (const char *s : {"a", "b", "c"}) ASSERT_TRUE(log.append(s, &r).is_ok());
  int visited = 0;
  const Status s = log.for_each([&](RecordRef ref, std::string_view) {
    visited++;
    return ref == 1 ? Status::error("stop") : Status::ok();
  });
  EXPECT_FALSE(s.is_ok());
  EXPECT_EQ(s.message(), "stop");
  EXPECT_EQ(visited, 2);
}

TEST(MemoryRecordLogTest, CopyIsIndependent) {
  MemoryRecordLog log;
  RecordRef r;
  ASSERT_TRUE(log.append("abc", &r).is_ok());
  MemoryRecordLog copy = log;
  ASSERT_TRUE(log.overwrite(r, 0, "X").is_ok());
  ASSERT_TRUE(log.append("more", &r).is_ok());
  EXPECT_EQ(copy.size(), 1u);
  EXPECT_EQ(contents(copy)[0].second, "abc");
}

}  // namespace
}  // namespace vts::index

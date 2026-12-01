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

#include "index/doc_record.h"

#include <gtest/gtest.h>

#include <random>
#include <set>
#include <string>

namespace vts::index {
namespace {

DocRecord sample() {
  DocRecord r;
  r.ins_trx = 0x0102030405060708;
  r.del_trx = 0;
  r.length = 5;
  r.pk = std::string("k\0y", 3);
  r.terms = {{"cat", {0, 3}}, {"dog", {1}}, {"\xC3\xA9t\xC3\xA9", {4}}};
  return r;
}

DocRecord decode(const std::string &bytes) {
  DocRecord r;
  const Status s = decode_doc_record(bytes, &r);
  EXPECT_TRUE(s.is_ok()) << s.message();
  return r;
}

TEST(DocRecordTest, RoundTrips) {
  const DocRecord r = sample();
  EXPECT_EQ(decode(encode_doc_record(r)), r);

  DocRecord empty;
  empty.ins_trx = 7;
  EXPECT_EQ(decode(encode_doc_record(empty)), empty);

  DocRecord extremes = sample();
  extremes.ins_trx = ~uint64_t{0};
  extremes.del_trx = ~uint64_t{0} - 1;
  extremes.length = ~uint32_t{0};
  extremes.dead = true;
  extremes.terms = {{"a", {0, 0, ~uint32_t{0}}}, {std::string(2047, 'z'), {9}}};
  EXPECT_EQ(decode(encode_doc_record(extremes)), extremes);
}

TEST(DocRecordTest, RoundTripsRandomRecords) {
  std::mt19937 rng(17);
  for (int round = 0; round < 500; round++) {
    DocRecord r;
    r.ins_trx = (uint64_t{rng()} << 32) | rng();
    r.del_trx = rng() % 3 == 0 ? 0 : rng();
    r.dead = rng() % 4 == 0;
    r.pk = std::string(rng() % 40, '\0');
    for (char &c : r.pk) c = static_cast<char>(rng());
    std::set<std::string> words;
    const size_t n = rng() % 30;
    while (words.size() < n) {
      std::string w(1 + rng() % 12, 'a');
      for (char &c : w) c = static_cast<char>(1 + rng() % 255);
      words.insert(w);
    }
    for (const std::string &w : words) {
      RecordTerm t{w, {}};
      uint32_t p = rng() % 1000;
      const size_t tf = 1 + rng() % 5;
      for (size_t i = 0; i < tf; i++) {
        t.positions.push_back(p);
        p += rng() % 300;
      }
      r.length += static_cast<uint32_t>(t.positions.size());
      r.terms.push_back(t);
    }
    ASSERT_EQ(decode(encode_doc_record(r)), r) << "round " << round;
  }
}

TEST(DocRecordTest, InPlaceFieldsAreAtTheirOffsets) {
  std::string bytes = encode_doc_record(sample());
  const std::string flags = encode_record_flags(true);
  const std::string del = encode_record_trx(0xABCDEF);
  bytes.replace(kRecordFlagsOffset, flags.size(), flags);
  bytes.replace(kRecordDelTrxOffset, del.size(), del);

  DocRecord expected = sample();
  expected.dead = true;
  expected.del_trx = 0xABCDEF;
  EXPECT_EQ(decode(bytes), expected);
}

TEST(DocRecordTest, RejectsCorruptRecords) {
  const std::string good = encode_doc_record(sample());
  DocRecord r;
  // Every proper prefix is rejected.
  for (size_t n = 0; n < good.size(); n++) {
    EXPECT_FALSE(decode_doc_record(good.substr(0, n), &r).is_ok()) << n;
  }
  EXPECT_FALSE(decode_doc_record(good + "x", &r).is_ok());

  std::string bad_flags = good;
  bad_flags[0] = 0x02;
  EXPECT_FALSE(decode_doc_record(bad_flags, &r).is_ok());

  std::string bad_version = good;
  bad_version[17] = 9;
  EXPECT_FALSE(decode_doc_record(bad_version, &r).is_ok());

  DocRecord unsorted = sample();
  std::swap(unsorted.terms[0], unsorted.terms[1]);
  EXPECT_FALSE(decode_doc_record(encode_doc_record(unsorted), &r).is_ok());

  DocRecord duplicate = sample();
  duplicate.terms[1].term = duplicate.terms[0].term;
  EXPECT_FALSE(decode_doc_record(encode_doc_record(duplicate), &r).is_ok());

  DocRecord empty_term = sample();
  empty_term.terms.insert(empty_term.terms.begin(), RecordTerm{"", {0}});
  EXPECT_FALSE(decode_doc_record(encode_doc_record(empty_term), &r).is_ok());
}

}  // namespace
}  // namespace vts::index

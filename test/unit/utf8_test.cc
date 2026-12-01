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

#include "analysis/utf8.h"

#include <gtest/gtest.h>

#include <cstdint>

#include <string>

namespace vts::analysis {
namespace {

char32_t decode_one(std::string_view s, size_t *consumed) {
  size_t pos = 0;
  const char32_t cp = decode_utf8(s, &pos);
  *consumed = pos;
  return cp;
}

TEST(Utf8Test, DecodesAscii) {
  size_t n = 0;
  EXPECT_EQ(decode_one("A", &n), U'A');
  EXPECT_EQ(n, 1u);
  EXPECT_EQ(decode_one(std::string_view("\0", 1), &n), U'\0');
  EXPECT_EQ(n, 1u);
}

TEST(Utf8Test, DecodesMultiByte) {
  size_t n = 0;
  EXPECT_EQ(decode_one("\xC3\xA9", &n), 0xE9u);  // é
  EXPECT_EQ(n, 2u);
  EXPECT_EQ(decode_one("\xE2\x82\xAC", &n), 0x20ACu);  // €
  EXPECT_EQ(n, 3u);
  EXPECT_EQ(decode_one("\xF0\x9F\x98\x80", &n), 0x1F600u);  // emoji
  EXPECT_EQ(n, 4u);
  EXPECT_EQ(decode_one("\xF4\x8F\xBF\xBF", &n), 0x10FFFFu);
  EXPECT_EQ(n, 4u);
}

TEST(Utf8Test, MalformedSequencesYieldReplacementAndAdvanceOneByte) {
  const std::string cases[] = {
      "\x80",              // stray continuation byte
      "\xBF",              // stray continuation byte
      "\xC0\x80",          // overlong NUL
      "\xC1\xBF",          // overlong
      "\xE0\x80\x80",      // overlong 3-byte
      "\xF0\x80\x80\x80",  // overlong 4-byte
      "\xED\xA0\x80",      // surrogate U+D800
      "\xED\xBF\xBF",      // surrogate U+DFFF
      "\xF4\x90\x80\x80",  // above U+10FFFF
      "\xF5\x80\x80\x80",  // invalid lead byte
      "\xFF",              // invalid lead byte
      "\xC3",              // truncated 2-byte
      "\xE2\x82",          // truncated 3-byte
      "\xF0\x9F\x98",      // truncated 4-byte
      "\xE2\x28\xA1",      // bad continuation
  };
  for (const std::string &s : cases) {
    size_t n = 0;
    EXPECT_EQ(decode_one(s, &n), kReplacementChar) << testing::PrintToString(s);
    EXPECT_EQ(n, 1u) << testing::PrintToString(s);
  }
}

TEST(Utf8Test, ResynchronizesAfterMalformedByte) {
  const std::string s = "\xC3(\xE2\x82\xAC";
  size_t pos = 0;
  EXPECT_EQ(decode_utf8(s, &pos), kReplacementChar);
  EXPECT_EQ(decode_utf8(s, &pos), U'(');
  EXPECT_EQ(decode_utf8(s, &pos), 0x20ACu);
  EXPECT_EQ(pos, s.size());
}

TEST(Utf8Test, RoundTripsAllScalarValues) {
  for (char32_t cp = 0; cp <= kMaxCodePoint; cp++) {
    if (cp >= 0xD800 && cp <= 0xDFFF) continue;
    std::string s;
    append_utf8(cp, &s);
    size_t pos = 0;
    ASSERT_EQ(decode_utf8(s, &pos), cp) << std::hex << static_cast<uint32_t>(cp);
    ASSERT_EQ(pos, s.size()) << std::hex << static_cast<uint32_t>(cp);
  }
}

TEST(Utf8Test, EncodedLengths) {
  const std::pair<char32_t, size_t> cases[] = {
      {0x7F, 1}, {0x80, 2}, {0x7FF, 2}, {0x800, 3},
      {0xFFFF, 3}, {0x10000, 4}, {0x10FFFF, 4}};
  for (const auto &[cp, len] : cases) {
    std::string s;
    append_utf8(cp, &s);
    EXPECT_EQ(s.size(), len) << std::hex << static_cast<uint32_t>(cp);
  }
}

TEST(Utf8Test, AppendReplacesInvalidValues) {
  for (char32_t cp : {char32_t{0xD800}, char32_t{0xDFFF}, char32_t{0x110000},
                      char32_t{0xFFFFFFFF}}) {
    std::string s;
    append_utf8(cp, &s);
    EXPECT_EQ(s, "\xEF\xBF\xBD") << std::hex << static_cast<uint32_t>(cp);
  }
}

TEST(Utf8Test, CountsCodePoints) {
  EXPECT_EQ(count_code_points(""), 0u);
  EXPECT_EQ(count_code_points("abc"), 3u);
  EXPECT_EQ(count_code_points("a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80"), 4u);
  // Each malformed byte counts as one.
  EXPECT_EQ(count_code_points("\xC3("), 2u);
  EXPECT_EQ(count_code_points("\xE2\x82"), 2u);
}

}  // namespace
}  // namespace vts::analysis

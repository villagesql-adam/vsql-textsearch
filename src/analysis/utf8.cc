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

#include <cstdint>

namespace vts::analysis {

namespace {

bool is_continuation(unsigned char b) { return (b & 0xC0) == 0x80; }

bool is_surrogate(char32_t cp) { return cp >= 0xD800 && cp <= 0xDFFF; }

}  // namespace

char32_t decode_utf8(std::string_view s, size_t *pos) {
  const auto *p = reinterpret_cast<const unsigned char *>(s.data()) + *pos;
  const size_t left = s.size() - *pos;
  const unsigned char b0 = p[0];

  if (b0 < 0x80) {
    *pos += 1;
    return b0;
  }

  size_t len;
  char32_t cp;
  char32_t min;
  if (b0 >= 0xC2 && b0 <= 0xDF) {
    len = 2;
    cp = b0 & 0x1F;
    min = 0x80;
  } else if (b0 >= 0xE0 && b0 <= 0xEF) {
    len = 3;
    cp = b0 & 0x0F;
    min = 0x800;
  } else if (b0 >= 0xF0 && b0 <= 0xF4) {
    len = 4;
    cp = b0 & 0x07;
    min = 0x10000;
  } else {
    // Continuation byte, 0xC0/0xC1 (always overlong), or 0xF5..0xFF.
    *pos += 1;
    return kReplacementChar;
  }

  if (left < len) {
    *pos += 1;
    return kReplacementChar;
  }
  for (size_t i = 1; i < len; i++) {
    if (!is_continuation(p[i])) {
      *pos += 1;
      return kReplacementChar;
    }
    cp = (cp << 6) | (p[i] & 0x3F);
  }
  if (cp < min || cp > kMaxCodePoint || is_surrogate(cp)) {
    *pos += 1;
    return kReplacementChar;
  }
  *pos += len;
  return cp;
}

void append_utf8(char32_t cp, std::string *out) {
  if (cp > kMaxCodePoint || is_surrogate(cp)) cp = kReplacementChar;
  if (cp < 0x80) {
    out->push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

size_t count_code_points(std::string_view s) {
  size_t n = 0;
  for (size_t pos = 0; pos < s.size(); n++) decode_utf8(s, &pos);
  return n;
}

}  // namespace vts::analysis

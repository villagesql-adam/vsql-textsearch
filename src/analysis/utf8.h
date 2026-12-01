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

#ifndef VTS_ANALYSIS_UTF8_H
#define VTS_ANALYSIS_UTF8_H

#include <cstddef>
#include <string>
#include <string_view>

namespace vts::analysis {

inline constexpr char32_t kReplacementChar = 0xFFFD;
inline constexpr char32_t kMaxCodePoint = 0x10FFFF;

// Decodes the code point that starts at s[*pos] and advances *pos past it.
// A malformed sequence (stray continuation byte, missing or bad continuation
// byte, overlong form, surrogate, value above U+10FFFF, or a sequence cut off
// by the end of s) yields kReplacementChar and advances *pos by one byte.
// Requires *pos < s.size().
char32_t decode_utf8(std::string_view s, size_t *pos);

// Appends the UTF-8 encoding of cp. Surrogates and values above U+10FFFF are
// written as kReplacementChar.
void append_utf8(char32_t cp, std::string *out);

// Number of code points in s, counting each malformed byte as one.
size_t count_code_points(std::string_view s);

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_UTF8_H

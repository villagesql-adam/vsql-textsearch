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

#ifndef VTS_TEST_UNIT_TEST_UTIL_H
#define VTS_TEST_UNIT_TEST_UTIL_H

#include <cstdint>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "analysis/analyzer.h"
#include "analysis/token.h"
#include "analysis/tokenizer.h"
#include "analysis/utf8.h"

namespace vts::analysis::test {

// A token copied out of a callback.
struct Tok {
  std::string term;
  uint32_t position;
  bool operator==(const Tok &) const = default;
};

inline std::ostream &operator<<(std::ostream &os, const Tok &t) {
  return os << '"' << t.term << "\"@" << t.position;
}

inline std::vector<Tok> tokenize(const Tokenizer &tokenizer,
                                 std::string_view text) {
  std::vector<Tok> out;
  tokenizer.tokenize(text, [&](const Token &t) {
    out.push_back(Tok{std::string(t.term), t.position});
  });
  return out;
}

inline std::vector<Tok> analyze(const Analyzer &analyzer,
                                std::string_view text) {
  std::vector<Tok> out;
  analyzer.analyze(text, [&](const Token &t) {
    out.push_back(Tok{std::string(t.term), t.position});
  });
  return out;
}

// Terms only, for tests that do not care about positions.
inline std::vector<std::string> terms(const std::vector<Tok> &tokens) {
  std::vector<std::string> out;
  for (const Tok &t : tokens) out.push_back(t.term);
  return out;
}

// Tokens numbered 0, 1, 2, ... from a list of terms.
inline std::vector<Tok> consecutive(const std::vector<std::string> &terms) {
  std::vector<Tok> out;
  for (size_t i = 0; i < terms.size(); i++) {
    out.push_back(Tok{terms[i], static_cast<uint32_t>(i)});
  }
  return out;
}

// True if s is well-formed UTF-8 (decoding never produces U+FFFD from a
// malformed byte).
inline bool is_valid_utf8(std::string_view s) {
  for (size_t pos = 0; pos < s.size();) {
    const size_t before = pos;
    const char32_t cp = decode_utf8(s, &pos);
    if (cp == kReplacementChar &&
        s.substr(before, pos - before) != "\xEF\xBF\xBD") {
      return false;
    }
  }
  return true;
}

inline std::string utf8(char32_t cp) {
  std::string s;
  append_utf8(cp, &s);
  return s;
}

}  // namespace vts::analysis::test

#endif  // VTS_TEST_UNIT_TEST_UTIL_H

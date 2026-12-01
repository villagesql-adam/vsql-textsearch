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

#ifndef VTS_ANALYSIS_ANALYZER_SPEC_H
#define VTS_ANALYSIS_ANALYZER_SPEC_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vts::analysis {

// One tokenizer or filter with its version and arguments, for example
// "length@1(1,255)". Names are [a-z0-9_]; arguments are [A-Za-z0-9_.-].
struct ComponentSpec {
  std::string name;
  uint32_t version = 0;
  std::vector<std::string> args;

  std::string to_string() const;
  bool operator==(const ComponentSpec &) const = default;
};

// A complete analyzer: a tokenizer followed by filters. An index records the
// canonical string of its analyzer and compares it with the code's analyzer
// when it is opened, so any change in how text is analyzed is detected.
//
// Canonical form:
//   english@1: unicode@1 | lowercase@1 | length@1(1,255) |
//              stopwords@1(english) | snowball@1(english)
// (on one line).
struct AnalyzerSpec {
  std::string name;
  uint32_t version = 0;
  ComponentSpec tokenizer;
  std::vector<ComponentSpec> filters;

  std::string to_string() const;

  // Parses the canonical form. Spaces around ':', '|', '(', ')' and ',' are
  // accepted. On error returns std::nullopt and sets *error.
  static std::optional<AnalyzerSpec> parse(std::string_view text,
                                           std::string *error);

  bool operator==(const AnalyzerSpec &) const = default;
};

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_ANALYZER_SPEC_H

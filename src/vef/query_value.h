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

// How a search reaches the index today: one value carrying the ranked query
// text and an optional filter, because a scan gets only one constant
// argument of its ORDER BY function. bm25_query(text, filter) builds the
// value, whose text may use the operators of query::ranked_clauses(); a
// plain string is plain ranked text with no filter.
//
//   ORDER BY bm25_distance(body, bm25_query('lazy fox', 'fox & !dog'))
//
// Only this transport is temporary: the filter's evaluation over postings
// (index::TextIndex::scan) does not depend on it.
// TODO(villagesql-indexing): pass the filter as its own argument once the
// server's KNN path takes more than one constant argument.

#ifndef VTS_VEF_QUERY_VALUE_H
#define VTS_VEF_QUERY_VALUE_H

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace vts::vef {

struct QueryValue {
  std::string_view text;
  std::optional<std::string_view> filter;
  bool operators = false;  // the text uses operators
};

// The value starts with this marker, then the text's length in decimal and
// ':', then the text, then, if there is a filter, the separator and the
// filter. The control characters keep it apart from text anyone would
// search for.
inline constexpr std::string_view kQueryValueMarker = "\x1f" "bm25_query\x1f";
inline constexpr char kFilterSeparator = '\x1f';

inline std::string encode_query_value(std::string_view text,
                                      std::optional<std::string_view> filter) {
  std::string out(kQueryValueMarker);
  out += std::to_string(text.size());
  out += ':';
  out += text;
  if (filter) {
    out += kFilterSeparator;
    out += *filter;
  }
  return out;
}

// What scores depend on, to match a scan with the calls that score its rows:
// the text, and whether it uses operators. The filter does not change
// scores.
inline std::string scoring_key(const QueryValue &q) {
  std::string key;
  if (q.operators) key += kFilterSeparator;
  key += q.text;
  return key;
}

// The parts of value, which views into it; false if it carries the marker
// but is malformed. A value without the marker is all ranked text.
inline bool decode_query_value(std::string_view value, QueryValue *out) {
  if (value.substr(0, kQueryValueMarker.size()) != kQueryValueMarker) {
    *out = QueryValue{value, std::nullopt};
    return true;
  }
  value.remove_prefix(kQueryValueMarker.size());
  const size_t colon = value.find(':');
  if (colon == std::string_view::npos || colon == 0 || colon > 10) {
    return false;
  }
  size_t length = 0;
  for (size_t i = 0; i < colon; i++) {
    const char c = value[i];
    if (c < '0' || c > '9') return false;
    length = length * 10 + static_cast<size_t>(c - '0');
  }
  value.remove_prefix(colon + 1);
  if (length > value.size()) return false;
  const std::string_view rest = value.substr(length);
  if (!rest.empty() && rest[0] != kFilterSeparator) return false;
  *out = QueryValue{value.substr(0, length), std::nullopt, true};
  if (!rest.empty()) out->filter = rest.substr(1);
  return true;
}

}  // namespace vts::vef

#endif  // VTS_VEF_QUERY_VALUE_H

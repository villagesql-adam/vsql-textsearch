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

// Reference semantics of Boolean queries: evaluates a query against one
// document's terms directly. It defines what a match is and serves as the
// oracle for the index's posting-list evaluation; it is not meant to be fast.

#ifndef VTS_QUERY_REFERENCE_H
#define VTS_QUERY_REFERENCE_H

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "analysis/analyzer.h"
#include "query/query.h"

namespace vts::query {

// The analyzed terms of one document and the positions of each, ascending.
class DocumentTerms {
 public:
  static DocumentTerms analyze(const analysis::Analyzer &analyzer,
                               std::string_view text);

  void add(std::string term, uint32_t position);

  // Positions of exactly term, or nullptr.
  const std::vector<uint32_t> *positions(std::string_view term) const;

  // True if term (or, with prefix, any term starting with it) occurs at
  // position.
  bool has_at(std::string_view term, bool prefix, uint32_t position) const;

  // True if term (or any term starting with it) occurs anywhere.
  bool has(std::string_view term, bool prefix) const;

  // Positions where term occurs; with prefix, of every term starting with it.
  std::vector<uint32_t> all_positions(std::string_view term, bool prefix) const;

 private:
  std::map<std::string, std::vector<uint32_t>, std::less<>> terms_;
};

// True if the document matches the query. An empty query matches nothing.
bool matches(const BooleanQuery &query, const DocumentTerms &document);
bool matches(const Node &node, const DocumentTerms &document);

}  // namespace vts::query

#endif  // VTS_QUERY_REFERENCE_H

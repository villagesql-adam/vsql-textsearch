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


// A Boolean filter over document text: whether a text matches a query in
// the syntax of query.h. It parses the query once and evaluates it against
// each text with the reference semantics (reference.h), analyzing the text
// with the same analyzer as the query. It knows nothing of indexes or SQL,
// so any caller with a document's text can use it.

#ifndef VTS_QUERY_TEXT_MATCHER_H
#define VTS_QUERY_TEXT_MATCHER_H

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "analysis/analyzer.h"
#include "query/query.h"

namespace vts::query {

class TextMatcher {
 public:
  // Parses filter with analyzer, which the matcher keeps. On a syntax error
  // returns std::nullopt and sets *error. Every valid query is accepted,
  // also one like !a that postings alone cannot answer: the text is enough.
  static std::optional<TextMatcher> parse(
      std::shared_ptr<const analysis::Analyzer> analyzer,
      std::string_view filter, std::string *error);

  // True if text matches the filter. A filter with no terms left (only
  // stopwords) matches nothing.
  bool matches(std::string_view text) const;

  const BooleanQuery &query() const { return query_; }

 private:
  TextMatcher(std::shared_ptr<const analysis::Analyzer> analyzer,
              BooleanQuery query)
      : analyzer_(std::move(analyzer)), query_(std::move(query)) {}

  std::shared_ptr<const analysis::Analyzer> analyzer_;
  BooleanQuery query_;
};

}  // namespace vts::query

#endif  // VTS_QUERY_TEXT_MATCHER_H

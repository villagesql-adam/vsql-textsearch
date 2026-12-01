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


#include "query/text_matcher.h"

#include <utility>

#include "query/reference.h"

namespace vts::query {

std::optional<TextMatcher> TextMatcher::parse(
    std::shared_ptr<const analysis::Analyzer> analyzer,
    std::string_view filter, std::string *error) {
  std::optional<BooleanQuery> query =
      BooleanQuery::parse(*analyzer, filter, error);
  if (!query) return std::nullopt;
  return TextMatcher(std::move(analyzer), std::move(*query));
}

bool TextMatcher::matches(std::string_view text) const {
  if (query_.empty()) return false;
  return query::matches(query_, DocumentTerms::analyze(*analyzer_, text));
}

}  // namespace vts::query

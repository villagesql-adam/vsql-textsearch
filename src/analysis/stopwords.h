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

#ifndef VTS_ANALYSIS_STOPWORDS_H
#define VTS_ANALYSIS_STOPWORDS_H

#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace vts::analysis {

// A set of words to drop. Built-in lists are the Snowball/PostgreSQL lists in
// third_party/stopwords, embedded at build time; an index stores a copy of
// any other list so later edits cannot change it.
class StopwordList {
 public:
  // Builds a list from words, one per element. Empty words are ignored.
  explicit StopwordList(const std::vector<std::string> &words);

  // Parses the .stop file format: one word per line, blank lines ignored,
  // surrounding spaces and a trailing '\r' removed.
  static StopwordList parse(std::string_view text);

  // The built-in list for a language name such as "english", or nullptr.
  static std::shared_ptr<const StopwordList> builtin(std::string_view name);

  // Names of the built-in lists, sorted.
  static std::vector<std::string_view> builtin_names();

  bool contains(std::string_view word) const;
  size_t size() const { return words_.size(); }

  // All words, sorted; an index copies them to keep its list fixed.
  const std::set<std::string, std::less<>> &words() const { return words_; }

 private:
  std::set<std::string, std::less<>> words_;
};

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_STOPWORDS_H

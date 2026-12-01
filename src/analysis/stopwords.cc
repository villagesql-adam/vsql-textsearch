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

#include "analysis/stopwords.h"

#include <algorithm>
#include <map>
#include <mutex>

#include "analysis/stopwords_data.h"

namespace vts::analysis {

StopwordList::StopwordList(const std::vector<std::string> &words) {
  for (const std::string &w : words) {
    if (!w.empty()) words_.insert(w);
  }
}

StopwordList StopwordList::parse(std::string_view text) {
  std::vector<std::string> words;
  while (!text.empty()) {
    const size_t eol = text.find('\n');
    std::string_view line = text.substr(0, eol);
    text = eol == std::string_view::npos ? std::string_view{}
                                         : text.substr(eol + 1);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' ||
                             line.back() == '\t')) {
      line.remove_suffix(1);
    }
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
      line.remove_prefix(1);
    }
    if (!line.empty()) words.emplace_back(line);
  }
  return StopwordList(words);
}

std::shared_ptr<const StopwordList> StopwordList::builtin(
    std::string_view name) {
  static std::mutex mutex;
  static std::map<std::string, std::shared_ptr<const StopwordList>,
                  std::less<>>
      cache;

  const std::span<const BuiltinStopwords> lists = builtin_stopwords();
  const auto it =
      std::find_if(lists.begin(), lists.end(),
                   [name](const BuiltinStopwords &b) { return b.name == name; });
  if (it == lists.end()) return nullptr;

  std::lock_guard<std::mutex> lock(mutex);
  auto cached = cache.find(name);
  if (cached == cache.end()) {
    cached = cache
                 .emplace(std::string(name), std::make_shared<StopwordList>(
                                                 parse(it->text)))
                 .first;
  }
  return cached->second;
}

std::vector<std::string_view> StopwordList::builtin_names() {
  std::vector<std::string_view> names;
  for (const BuiltinStopwords &b : builtin_stopwords()) names.push_back(b.name);
  std::sort(names.begin(), names.end());
  return names;
}

bool StopwordList::contains(std::string_view word) const {
  return words_.contains(word);
}

}  // namespace vts::analysis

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

#ifndef VTS_ANALYSIS_STOPWORDS_DATA_H
#define VTS_ANALYSIS_STOPWORDS_DATA_H

#include <span>
#include <string_view>

namespace vts::analysis {

// One embedded stopword file: the file's base name and its contents.
struct BuiltinStopwords {
  std::string_view name;
  std::string_view text;
};

// Defined in stopwords_data.cc, generated at build time from
// third_party/stopwords/*.stop by gen_stopwords.cmake.
std::span<const BuiltinStopwords> builtin_stopwords();

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_STOPWORDS_DATA_H

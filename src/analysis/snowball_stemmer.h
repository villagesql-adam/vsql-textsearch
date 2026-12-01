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

#ifndef VTS_ANALYSIS_SNOWBALL_STEMMER_H
#define VTS_ANALYSIS_SNOWBALL_STEMMER_H

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace vts::analysis {

// A Snowball stemming algorithm for one language, working on UTF-8.
//
// Snowball's stemmer state is not thread-safe; each thread keeps its own
// state per language, created on first use and freed when the thread exits.
// SnowballStemmer objects themselves are immutable and live for the whole
// process.
class SnowballStemmer {
 public:
  // The stemmer for a language name such as "english", or nullptr if there
  // is none. Names are Snowball's module names (lowercase).
  static const SnowballStemmer *find(std::string_view language);

  // All available language names, sorted.
  static std::vector<std::string_view> languages();

  std::string_view language() const;

  // Stems word (UTF-8, expected lowercase) into *out. If Snowball cannot
  // allocate its state, the word is copied unchanged.
  void stem(std::string_view word, std::string *out) const;

 private:
  explicit SnowballStemmer(size_t index) : index_(index) {}
  static const std::vector<SnowballStemmer> &all();

  size_t index_;  // into the module table in snowball_stemmer.cc
};

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_SNOWBALL_STEMMER_H

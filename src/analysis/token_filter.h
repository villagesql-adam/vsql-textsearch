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

#ifndef VTS_ANALYSIS_TOKEN_FILTER_H
#define VTS_ANALYSIS_TOKEN_FILTER_H

#include <cstdint>
#include <memory>
#include <string>

#include "analysis/snowball_stemmer.h"
#include "analysis/stopwords.h"

namespace vts::analysis {

// Rewrites or drops one token. The term is valid UTF-8 on input and must be
// valid UTF-8 on output. Returning false drops the token; the analyzer keeps
// its position so later tokens keep theirs. Implementations are immutable and
// safe to share between threads.
class TokenFilter {
 public:
  virtual ~TokenFilter() = default;
  virtual bool apply(std::string *term) const = 0;
};

// Simple case folding (see fold_case in unicode.h).
class LowercaseFilter final : public TokenFilter {
 public:
  bool apply(std::string *term) const override;
};

// Removes a trailing possessive: an apostrophe (U+0027, U+2019 or U+FF07)
// followed by s or S, as Lucene's EnglishPossessiveFilter does. Comes
// before lowercase.
class PossessiveFilter final : public TokenFilter {
 public:
  bool apply(std::string *term) const override;
};

// Keeps tokens of min..max code points (inclusive).
class LengthFilter final : public TokenFilter {
 public:
  LengthFilter(uint32_t min, uint32_t max) : min_(min), max_(max) {}
  bool apply(std::string *term) const override;

 private:
  uint32_t min_;
  uint32_t max_;
};

// Drops tokens that are in the stopword list. Compares the term as it is at
// this point of the chain, so it normally follows lowercase.
class StopwordFilter final : public TokenFilter {
 public:
  explicit StopwordFilter(std::shared_ptr<const StopwordList> list)
      : list_(std::move(list)) {}
  bool apply(std::string *term) const override;

 private:
  std::shared_ptr<const StopwordList> list_;
};

// Replaces the term with its Snowball stem. Snowball stemmers expect
// lowercase input.
class SnowballFilter final : public TokenFilter {
 public:
  explicit SnowballFilter(const SnowballStemmer &stemmer)
      : stemmer_(stemmer) {}
  bool apply(std::string *term) const override;

 private:
  const SnowballStemmer &stemmer_;
};

// Martin Porter's reference C implementation of his stemmer, which Lucene's
// PorterStemFilter follows. It departs from the published algorithm, and
// from Snowball's porter, in three places: terms of one or two characters
// are not stemmed, -bli becomes -ble, and -logi becomes -log. Expects
// lowercase input.
class PorterCFilter final : public TokenFilter {
 public:
  bool apply(std::string *term) const override;
};

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_TOKEN_FILTER_H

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

#ifndef VTS_ANALYSIS_TOKENIZER_H
#define VTS_ANALYSIS_TOKENIZER_H

#include <cstdint>
#include <string_view>

#include "analysis/token.h"

namespace vts::analysis {

// Splits text into tokens. Tokenizers only split: they never change case,
// drop stopwords or stem; token filters do that.
//
// Input is UTF-8; malformed bytes never end up in a token. Every token passed
// to the sink is valid, non-empty UTF-8, and positions count up from 0
// without gaps. Implementations are stateless and safe to share between
// threads.
class Tokenizer {
 public:
  virtual ~Tokenizer() = default;
  virtual void tokenize(std::string_view utf8, TokenSink out) const = 0;
};

// Word tokenizer following UAX #29 word boundaries for the subset described
// in unicode.h: runs of letters and digits form words, apostrophes and
// periods join letters ("don't", "e.g"), commas, periods and semicolons join
// digits ("3.14", "1,000"), underscores join words ("snake_case"), each Han
// ideograph and Hiragana character is a token of its own, and Katakana runs
// form one token. Tokens without a letter, digit or Katakana character (a
// lone "_") are dropped.
//
// Version 2 follows UAX #29 (and Lucene's StandardTokenizer) in two more
// places: colons join letters ("LDL:HDL"), and each Extended_Pictographic
// character (emoji, U+00A9, U+00AE, U+2122) is a token by itself. Version 1
// treats both as separators.
class UnicodeTokenizer final : public Tokenizer {
 public:
  explicit UnicodeTokenizer(uint32_t version = 1) : version_(version) {}
  void tokenize(std::string_view utf8, TokenSink out) const override;
  uint32_t version() const { return version_; }

 private:
  uint32_t version_;
};

// Splits at whitespace only (ASCII and Unicode spaces). Punctuation stays in
// the tokens. Malformed bytes become U+FFFD.
class WhitespaceTokenizer final : public Tokenizer {
 public:
  void tokenize(std::string_view utf8, TokenSink out) const override;
};

// Character n-grams of length n over each run of letters, digits, ideographs
// and Katakana (as classified in unicode.h), so n-grams never span whitespace
// or punctuation. A run shorter than n is emitted whole. Combining marks stay
// attached to the character before them and do not count towards n.
class NgramTokenizer final : public Tokenizer {
 public:
  explicit NgramTokenizer(uint32_t n) : n_(n) {}
  void tokenize(std::string_view utf8, TokenSink out) const override;
  uint32_t n() const { return n_; }

 private:
  uint32_t n_;
};

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_TOKENIZER_H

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

// Character properties for word breaking and case folding.
//
// These are a compact subset of the Unicode tables (version 1): character
// classes follow the Word_Break property of UAX #29 for the scripts and
// punctuation listed in unicode.cc, and case folding covers the scripts with
// simple one-to-one mappings listed there. Any change to these tables changes
// how text is tokenized, so it must come with a new version of the components
// that use them (unicode@N, ngram@N, lowercase@N).

#ifndef VTS_ANALYSIS_UNICODE_H
#define VTS_ANALYSIS_UNICODE_H

#include <cstdint>

namespace vts::analysis {

enum class CharClass : uint8_t {
  // Whitespace, punctuation, symbols, emoji, unassigned and private use.
  kSeparator,
  // Letters of alphabetic scripts, and Hangul.
  kLetter,
  // Decimal digits that join with '.', ',' and ';' (ASCII, Arabic-Indic,
  // Devanagari, fullwidth).
  kDigit,
  // Combining marks and format characters (ZWJ, ZWNJ, variation selectors):
  // part of the token they follow, ignored elsewhere.
  kExtend,
  // Han ideographs and Hiragana: each is a token by itself.
  kIdeographic,
  // Katakana: runs of Katakana form one token.
  kKatakana,
  // Joins letters only, as in "l·l" (U+00B7, U+0387, U+2027).
  kMidLetter,
  // Joins digits only, as in "1,000" (',' and ';').
  kMidNum,
  // Joins letters with letters and digits with digits ('\'', '.', U+2019).
  kMidNumLet,
  // Connector punctuation that is part of a token ('_', U+203F).
  kExtendNumLet,
  // Colons (':', U+FE13, U+FE55, U+FF1A): join letters from tokenizer
  // version 2 on, as UAX #29 MidLetter; separators in version 1.
  kColon,
  // Letters among the Letterlike Symbols (U+2100..U+214F: U+212B ANGSTROM
  // SIGN, U+2113 SCRIPT SMALL L, ...): letters from tokenizer version 2 on;
  // separators in version 1.
  kLetterlike,
  // Extended_Pictographic (emoji and symbols such as U+00A9, U+00AE,
  // U+2122): each is a token by itself from tokenizer version 2 on;
  // separators in version 1.
  kPictographic,
};

CharClass classify(char32_t cp);

// Simple case folding: maps cp to its lowercase form where the subset has a
// one-to-one mapping, otherwise returns cp. Never changes cp's class, except
// that Letterlike Symbols fold to ordinary letters (U+212B ANGSTROM SIGN to
// U+00E5, U+212A KELVIN SIGN to 'k').
char32_t fold_case(char32_t cp);

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_UNICODE_H

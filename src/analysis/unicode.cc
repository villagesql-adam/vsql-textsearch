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

#include "analysis/unicode.h"

#include <algorithm>
#include <iterator>

namespace vts::analysis {

namespace {

using C = CharClass;

// Class boundaries: each entry's class applies from its code point up to the
// next entry's. Sorted by code point; the first entry is 0.
//
// Known deviations from UAX #29: Indic digits other than Devanagari count as
// letters; Thai, Lao, Khmer and Myanmar text is not segmented into words
// (needs a dictionary); an emoji sequence joined by ZWJ is not one token.
// Colons and Extended_Pictographic are classified separately (kColon,
// kPictographic) so that tokenizer version 1 can keep treating them as
// separators.
struct Boundary {
  char32_t start;
  CharClass cls;
};

struct CodeRange {
  char32_t first;
  char32_t last;
};

// Extended_Pictographic=Yes, from Unicode 15.1 emoji-data.txt (see
// third_party/README.md), ranges merged.
constexpr CodeRange kPictographic[] = {
    {0x00A9, 0x00A9}, {0x00AE, 0x00AE}, {0x203C, 0x203C}, {0x2049, 0x2049},
    {0x2122, 0x2122}, {0x2139, 0x2139}, {0x2194, 0x2199}, {0x21A9, 0x21AA},
    {0x231A, 0x231B}, {0x2328, 0x2328}, {0x2388, 0x2388}, {0x23CF, 0x23CF},
    {0x23E9, 0x23F3}, {0x23F8, 0x23FA}, {0x24C2, 0x24C2}, {0x25AA, 0x25AB},
    {0x25B6, 0x25B6}, {0x25C0, 0x25C0}, {0x25FB, 0x25FE}, {0x2600, 0x2605},
    {0x2607, 0x2612}, {0x2614, 0x2685}, {0x2690, 0x2705}, {0x2708, 0x2712},
    {0x2714, 0x2714}, {0x2716, 0x2716}, {0x271D, 0x271D}, {0x2721, 0x2721},
    {0x2728, 0x2728}, {0x2733, 0x2734}, {0x2744, 0x2744}, {0x2747, 0x2747},
    {0x274C, 0x274C}, {0x274E, 0x274E}, {0x2753, 0x2755}, {0x2757, 0x2757},
    {0x2763, 0x2767}, {0x2795, 0x2797}, {0x27A1, 0x27A1}, {0x27B0, 0x27B0},
    {0x27BF, 0x27BF}, {0x2934, 0x2935}, {0x2B05, 0x2B07}, {0x2B1B, 0x2B1C},
    {0x2B50, 0x2B50}, {0x2B55, 0x2B55}, {0x3030, 0x3030}, {0x303D, 0x303D},
    {0x3297, 0x3297}, {0x3299, 0x3299}, {0x1F000, 0x1F0FF},
    {0x1F10D, 0x1F10F}, {0x1F12F, 0x1F12F}, {0x1F16C, 0x1F171},
    {0x1F17E, 0x1F17F}, {0x1F18E, 0x1F18E}, {0x1F191, 0x1F19A},
    {0x1F1AD, 0x1F1E5}, {0x1F201, 0x1F20F}, {0x1F21A, 0x1F21A},
    {0x1F22F, 0x1F22F}, {0x1F232, 0x1F23A}, {0x1F23C, 0x1F23F},
    {0x1F249, 0x1F3FA}, {0x1F400, 0x1F53D}, {0x1F546, 0x1F64F},
    {0x1F680, 0x1F6FF}, {0x1F774, 0x1F77F}, {0x1F7D5, 0x1F7FF},
    {0x1F80C, 0x1F80F}, {0x1F848, 0x1F84F}, {0x1F85A, 0x1F85F},
    {0x1F888, 0x1F88F}, {0x1F8AE, 0x1F8FF}, {0x1F90C, 0x1F93A},
    {0x1F93C, 0x1F945}, {0x1F947, 0x1FAFF}, {0x1FC00, 0x1FFFD},
};

// General category L* in the Letterlike Symbols block.
constexpr char32_t kLetterlike[] = {
    0x2102, 0x2107, 0x210A, 0x210B, 0x210C, 0x210D, 0x210E, 0x210F, 0x2110,
    0x2111, 0x2112, 0x2113, 0x2115, 0x2119, 0x211A, 0x211B, 0x211C, 0x211D,
    0x2124, 0x2126, 0x2128, 0x212A, 0x212B, 0x212C, 0x212D, 0x212F, 0x2130,
    0x2131, 0x2132, 0x2133, 0x2134, 0x2135, 0x2136, 0x2137, 0x2138, 0x2139,
    0x213C, 0x213D, 0x213E, 0x213F, 0x2145, 0x2146, 0x2147, 0x2148, 0x2149,
    0x214E};

constexpr Boundary kBoundaries[] = {
    {0x0000, C::kSeparator},
    {0x0027, C::kMidNumLet},  // apostrophe
    {0x0028, C::kSeparator},
    {0x002C, C::kMidNum},  // ,
    {0x002D, C::kSeparator},
    {0x002E, C::kMidNumLet},  // .
    {0x002F, C::kSeparator},
    {0x0030, C::kDigit},
    {0x003A, C::kSeparator},
    {0x003B, C::kMidNum},  // ;
    {0x003C, C::kSeparator},
    {0x0041, C::kLetter},
    {0x005B, C::kSeparator},
    {0x005F, C::kExtendNumLet},  // _
    {0x0060, C::kSeparator},
    {0x0061, C::kLetter},
    {0x007B, C::kSeparator},
    {0x00AA, C::kLetter},  // feminine ordinal
    {0x00AB, C::kSeparator},
    {0x00AD, C::kExtend},  // soft hyphen
    {0x00AE, C::kSeparator},
    {0x00B5, C::kLetter},  // micro sign
    {0x00B6, C::kSeparator},
    {0x00B7, C::kMidLetter},  // middle dot
    {0x00B8, C::kSeparator},
    {0x00BA, C::kLetter},  // masculine ordinal
    {0x00BB, C::kSeparator},
    {0x00C0, C::kLetter},
    {0x00D7, C::kSeparator},  // multiplication sign
    {0x00D8, C::kLetter},
    {0x00F7, C::kSeparator},  // division sign
    {0x00F8, C::kLetter},     // Latin, IPA, modifier letters
    {0x0300, C::kExtend},     // combining diacritical marks
    {0x0370, C::kLetter},     // Greek
    {0x037E, C::kSeparator},  // Greek question mark
    {0x037F, C::kLetter},
    {0x0384, C::kSeparator},  // tonos, dialytika tonos
    {0x0386, C::kLetter},
    {0x0387, C::kMidLetter},  // ano teleia
    {0x0388, C::kLetter},     // Greek, Coptic, Cyrillic
    {0x0482, C::kSeparator},  // Cyrillic thousands sign
    {0x0483, C::kExtend},     // Cyrillic combining marks
    {0x048A, C::kLetter},
    {0x0530, C::kSeparator},
    {0x0531, C::kLetter},  // Armenian
    {0x0557, C::kSeparator},
    {0x0559, C::kLetter},
    {0x055A, C::kSeparator},  // Armenian punctuation
    {0x0560, C::kLetter},
    {0x0589, C::kSeparator},
    {0x0591, C::kExtend},  // Hebrew points
    {0x05BE, C::kSeparator},
    {0x05BF, C::kExtend},
    {0x05C0, C::kSeparator},
    {0x05C1, C::kExtend},
    {0x05C3, C::kSeparator},
    {0x05C4, C::kExtend},
    {0x05C6, C::kSeparator},
    {0x05C7, C::kExtend},
    {0x05C8, C::kSeparator},
    {0x05D0, C::kLetter},  // Hebrew letters
    {0x05F5, C::kSeparator},
    {0x0610, C::kExtend},  // Arabic marks
    {0x061B, C::kSeparator},
    {0x0620, C::kLetter},  // Arabic letters
    {0x064B, C::kExtend},
    {0x0660, C::kDigit},  // Arabic-Indic digits
    {0x066A, C::kSeparator},
    {0x066E, C::kLetter},
    {0x0670, C::kExtend},
    {0x0671, C::kLetter},
    {0x06D4, C::kSeparator},
    {0x06D5, C::kLetter},
    {0x06D6, C::kExtend},
    {0x06DD, C::kSeparator},
    {0x06DF, C::kExtend},
    {0x06E5, C::kLetter},
    {0x06E7, C::kExtend},
    {0x06E9, C::kSeparator},
    {0x06EA, C::kExtend},
    {0x06EE, C::kLetter},
    {0x06F0, C::kDigit},  // extended Arabic-Indic digits
    {0x06FA, C::kLetter},
    {0x0700, C::kSeparator},  // Syriac punctuation
    {0x0710, C::kLetter},     // Syriac through Devanagari
    {0x0964, C::kSeparator},  // danda, double danda
    {0x0966, C::kDigit},      // Devanagari digits
    {0x0970, C::kSeparator},
    {0x0971, C::kLetter},  // Indic scripts
    {0x0E3F, C::kSeparator},  // Thai currency
    {0x0E40, C::kLetter},
    {0x0E4F, C::kSeparator},
    {0x0E50, C::kLetter},
    {0x0E5A, C::kSeparator},
    {0x0E5C, C::kLetter},  // Lao, Tibetan
    {0x0F01, C::kSeparator},  // Tibetan marks and punctuation
    {0x0F18, C::kLetter},
    {0x104A, C::kSeparator},  // Myanmar punctuation
    {0x1050, C::kLetter},     // Myanmar, Georgian
    {0x10FB, C::kSeparator},
    {0x10FC, C::kLetter},  // Georgian, Hangul Jamo, Ethiopic
    {0x1360, C::kSeparator},  // Ethiopic punctuation
    {0x1369, C::kLetter},
    {0x1400, C::kSeparator},  // Canadian syllabics hyphen
    {0x1401, C::kLetter},
    {0x166D, C::kSeparator},
    {0x166F, C::kLetter},
    {0x1680, C::kSeparator},  // Ogham space
    {0x1681, C::kLetter},
    {0x169B, C::kSeparator},
    {0x16A0, C::kLetter},  // Runic
    {0x16EB, C::kSeparator},
    {0x16EE, C::kLetter},
    {0x17D4, C::kSeparator},  // Khmer punctuation
    {0x17DB, C::kLetter},
    {0x1800, C::kSeparator},  // Mongolian punctuation
    {0x180B, C::kExtend},     // Mongolian variation selectors
    {0x1810, C::kLetter},
    {0x1AB0, C::kExtend},  // combining diacritical marks extended
    {0x1B00, C::kLetter},
    {0x1DC0, C::kExtend},  // combining diacritical marks supplement
    {0x1E00, C::kLetter},  // Latin extended additional, Greek extended
    {0x2000, C::kSeparator},  // spaces, general punctuation
    {0x200C, C::kExtend},     // ZWNJ, ZWJ
    {0x200E, C::kSeparator},
    {0x2019, C::kMidNumLet},  // right single quotation mark
    {0x201A, C::kSeparator},
    {0x2024, C::kMidNumLet},  // one dot leader
    {0x2025, C::kSeparator},
    {0x2027, C::kMidLetter},  // hyphenation point
    {0x2028, C::kSeparator},
    {0x203F, C::kExtendNumLet},  // undertie, character tie
    {0x2041, C::kSeparator},
    {0x2054, C::kExtendNumLet},  // inverted undertie
    {0x2055, C::kSeparator},
    {0x2060, C::kExtend},  // word joiner and invisible operators
    {0x2065, C::kSeparator},
    {0x2071, C::kLetter},  // superscript i
    {0x2072, C::kSeparator},
    {0x207F, C::kLetter},  // superscript n
    {0x2080, C::kSeparator},
    {0x2090, C::kLetter},  // subscript letters
    {0x209D, C::kSeparator},
    {0x20D0, C::kExtend},  // combining marks for symbols
    {0x2100, C::kSeparator},  // letterlike symbols through dingbats
    {0x2C00, C::kLetter},     // Glagolitic, Latin extended-C, Coptic
    {0x2CE5, C::kSeparator},
    {0x2CEB, C::kLetter},
    {0x2CF9, C::kSeparator},
    {0x2D00, C::kLetter},  // Georgian supplement, Tifinagh, Ethiopic
    {0x2D70, C::kSeparator},
    {0x2D71, C::kLetter},
    {0x2DE0, C::kExtend},  // Cyrillic extended-A
    {0x2E00, C::kSeparator},  // supplemental punctuation
    {0x2E80, C::kIdeographic},  // CJK radicals
    {0x2FE0, C::kSeparator},
    {0x3005, C::kIdeographic},  // iteration mark, closing mark, zero
    {0x3008, C::kSeparator},
    {0x3021, C::kIdeographic},  // Hangzhou numerals
    {0x302A, C::kExtend},
    {0x3030, C::kSeparator},
    {0x3031, C::kKatakana},  // vertical kana repeat marks
    {0x3036, C::kSeparator},
    {0x3038, C::kIdeographic},
    {0x303C, C::kSeparator},
    {0x3041, C::kIdeographic},  // Hiragana
    {0x3099, C::kExtend},       // combining kana voicing marks
    {0x309B, C::kKatakana},
    {0x309D, C::kIdeographic},  // Hiragana iteration marks
    {0x30A0, C::kKatakana},
    {0x30FB, C::kSeparator},  // Katakana middle dot
    {0x30FC, C::kKatakana},
    {0x3100, C::kLetter},  // Bopomofo, Hangul compatibility Jamo
    {0x31C0, C::kSeparator},  // CJK strokes
    {0x31F0, C::kKatakana},   // Katakana phonetic extensions
    {0x3200, C::kSeparator},  // enclosed CJK, CJK compatibility
    {0x3400, C::kIdeographic},  // CJK extension A
    {0x4DC0, C::kSeparator},    // Yijing hexagrams
    {0x4E00, C::kIdeographic},  // CJK unified ideographs
    {0xA000, C::kLetter},       // Yi
    {0xA490, C::kSeparator},    // Yi radicals
    {0xA4D0, C::kLetter},
    {0xA4FE, C::kSeparator},
    {0xA500, C::kLetter},
    {0xA60D, C::kSeparator},
    {0xA610, C::kLetter},
    {0xA6F2, C::kSeparator},
    {0xA6F8, C::kLetter},
    {0xA700, C::kSeparator},  // modifier tone letters
    {0xA717, C::kLetter},     // Latin extended-D and later
    {0xA830, C::kSeparator},  // Indic number forms
    {0xA840, C::kLetter},
    {0xAC00, C::kLetter},  // Hangul syllables
    {0xD800, C::kSeparator},  // surrogates, private use
    {0xF900, C::kIdeographic},  // CJK compatibility ideographs
    {0xFB00, C::kLetter},       // presentation forms
    {0xFD3E, C::kSeparator},
    {0xFD40, C::kLetter},
    {0xFDFC, C::kSeparator},
    {0xFE00, C::kExtend},  // variation selectors
    {0xFE10, C::kSeparator},
    {0xFE20, C::kExtend},  // combining half marks
    {0xFE30, C::kSeparator},
    {0xFE70, C::kLetter},  // Arabic presentation forms-B
    {0xFEFF, C::kSeparator},  // byte order mark
    {0xFF07, C::kMidNumLet},  // fullwidth apostrophe
    {0xFF08, C::kSeparator},
    {0xFF0C, C::kMidNum},  // fullwidth comma
    {0xFF0D, C::kSeparator},
    {0xFF0E, C::kMidNumLet},  // fullwidth full stop
    {0xFF0F, C::kSeparator},
    {0xFF10, C::kDigit},  // fullwidth digits
    {0xFF1A, C::kSeparator},
    {0xFF1B, C::kMidNum},  // fullwidth semicolon
    {0xFF1C, C::kSeparator},
    {0xFF21, C::kLetter},  // fullwidth Latin capitals
    {0xFF3B, C::kSeparator},
    {0xFF3F, C::kExtendNumLet},  // fullwidth low line
    {0xFF40, C::kSeparator},
    {0xFF41, C::kLetter},  // fullwidth Latin small letters
    {0xFF5B, C::kSeparator},
    {0xFF66, C::kKatakana},  // halfwidth Katakana
    {0xFF9E, C::kExtend},    // halfwidth voiced sound marks
    {0xFFA0, C::kLetter},    // halfwidth Hangul
    {0xFFDD, C::kSeparator},
    {0x10000, C::kLetter},  // historic scripts
    {0x1D000, C::kSeparator},  // musical and other symbols
    {0x1D400, C::kLetter},     // mathematical alphanumerics and later
    {0x1F000, C::kSeparator},  // cards, enclosed, emoji, symbols
    {0x20000, C::kIdeographic},  // CJK extensions B and later
    {0x40000, C::kSeparator},
    {0xE0000, C::kExtend},  // tags, variation selectors supplement
    {0xE1000, C::kSeparator},
};

// Simple folding for ranges where every even code point maps to the next odd
// one (or every odd one to the next even one).
struct PairRange {
  char32_t first;  // first uppercase code point
  char32_t last;   // last code point of the range
};

constexpr PairRange kEvenUpperPairs[] = {
    {0x0100, 0x012F}, {0x0132, 0x0137}, {0x014A, 0x0177}, {0x01DE, 0x01EF},
    {0x01F8, 0x021F}, {0x0222, 0x0233}, {0x0246, 0x024F}, {0x03D8, 0x03EF},
    {0x0460, 0x0481}, {0x048A, 0x04BF}, {0x04D0, 0x052F}, {0x1E00, 0x1E95},
    {0x1EA0, 0x1EFF}, {0x2C80, 0x2CE3}, {0xA640, 0xA66D}, {0xA680, 0xA69B},
    {0xA722, 0xA72F}, {0xA732, 0xA76F},
};

constexpr PairRange kOddUpperPairs[] = {
    {0x0139, 0x0148}, {0x0179, 0x017E}, {0x01CD, 0x01DC}, {0x04C1, 0x04CE},
};

// Ranges whose uppercase letters map to lowercase by a fixed offset.
struct OffsetRange {
  char32_t first;
  char32_t last;
  char32_t offset;
};

constexpr OffsetRange kOffsetRanges[] = {
    {0x0041, 0x005A, 32},     // Basic Latin
    {0x00C0, 0x00D6, 32},     // Latin-1
    {0x00D8, 0x00DE, 32},     // Latin-1
    {0x0388, 0x038A, 37},     // Greek with tonos
    {0x038E, 0x038F, 63},     // Greek with tonos
    {0x0391, 0x03A1, 32},     // Greek
    {0x03A3, 0x03AB, 32},     // Greek
    {0x0400, 0x040F, 80},     // Cyrillic
    {0x0410, 0x042F, 32},     // Cyrillic
    {0x0531, 0x0556, 48},     // Armenian
    {0x10A0, 0x10C5, 7264},   // Georgian
    {0xFF21, 0xFF3A, 32},     // fullwidth Latin
    {0x10400, 0x10427, 40},   // Deseret
};

struct SingleMapping {
  char32_t from;
  char32_t to;
};

constexpr SingleMapping kSingles[] = {
    {0x0130, 0x0069},  // capital I with dot above -> i
    {0x2126, 0x03C9},  // ohm sign -> omega
    {0x212A, 0x006B},  // kelvin sign -> k
    {0x212B, 0x00E5},  // angstrom sign -> a with ring above
    {0x2132, 0x214E},  // turned capital F
    {0x0178, 0x00FF},  // capital Y with diaeresis
    {0x017F, 0x0073},  // long s -> s
    {0x0386, 0x03AC},  // Greek capital alpha with tonos
    {0x038C, 0x03CC},  // Greek capital omicron with tonos
    {0x03C2, 0x03C3},  // final sigma -> sigma
    {0x04C0, 0x04CF},  // Cyrillic palochka
    {0x1E9E, 0x00DF},  // capital sharp s -> sharp s
};

}  // namespace

CharClass classify(char32_t cp) {
  if (cp > 0x10FFFF) return CharClass::kSeparator;
  if (cp == 0x003A || cp == 0xFE13 || cp == 0xFE55 || cp == 0xFF1A) {
    return CharClass::kColon;
  }
  if (cp >= 0x2100 && cp <= 0x214F &&
      std::binary_search(std::begin(kLetterlike), std::end(kLetterlike), cp)) {
    return CharClass::kLetterlike;
  }
  const auto it = std::upper_bound(
      std::begin(kBoundaries), std::end(kBoundaries), cp,
      [](char32_t value, const Boundary &b) { return value < b.start; });
  const CharClass cls = std::prev(it)->cls;
  if (cls != CharClass::kSeparator) return cls;
  const auto ep = std::upper_bound(
      std::begin(kPictographic), std::end(kPictographic), cp,
      [](char32_t value, const CodeRange &r) { return value < r.first; });
  if (ep != std::begin(kPictographic) && cp <= std::prev(ep)->last) {
    return CharClass::kPictographic;
  }
  return CharClass::kSeparator;
}

char32_t fold_case(char32_t cp) {
  if (cp < 0x41) return cp;
  for (const OffsetRange &r : kOffsetRanges) {
    if (cp >= r.first && cp <= r.last) return cp + r.offset;
  }
  for (const PairRange &r : kEvenUpperPairs) {
    if (cp >= r.first && cp <= r.last) return (cp % 2 == 0) ? cp + 1 : cp;
  }
  for (const PairRange &r : kOddUpperPairs) {
    if (cp >= r.first && cp <= r.last) return (cp % 2 == 1) ? cp + 1 : cp;
  }
  for (const SingleMapping &m : kSingles) {
    if (cp == m.from) return m.to;
  }
  return cp;
}

}  // namespace vts::analysis

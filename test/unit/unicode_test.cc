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

#include <gtest/gtest.h>

#include <cstdint>

#include "analysis/utf8.h"

namespace vts::analysis {
namespace {

using C = CharClass;

TEST(UnicodeTest, ClassifiesAscii) {
  EXPECT_EQ(classify(U'a'), C::kLetter);
  EXPECT_EQ(classify(U'Z'), C::kLetter);
  EXPECT_EQ(classify(U'0'), C::kDigit);
  EXPECT_EQ(classify(U'9'), C::kDigit);
  EXPECT_EQ(classify(U' '), C::kSeparator);
  EXPECT_EQ(classify(U'\t'), C::kSeparator);
  EXPECT_EQ(classify(U'-'), C::kSeparator);
  EXPECT_EQ(classify(U':'), C::kColon);
  EXPECT_EQ(classify(U'@'), C::kSeparator);
  EXPECT_EQ(classify(U'_'), C::kExtendNumLet);
  EXPECT_EQ(classify(U'\''), C::kMidNumLet);
  EXPECT_EQ(classify(U'.'), C::kMidNumLet);
  EXPECT_EQ(classify(U','), C::kMidNum);
  EXPECT_EQ(classify(U';'), C::kMidNum);
  EXPECT_EQ(classify(0x7F), C::kSeparator);
}

TEST(UnicodeTest, ClassifiesScripts) {
  const std::pair<char32_t, CharClass> cases[] = {
      {0x00E9, C::kLetter},       // é
      {0x00DF, C::kLetter},       // ß
      {0x00D7, C::kSeparator},    // ×
      {0x0436, C::kLetter},       // ж
      {0x03B1, C::kLetter},       // α
      {0x05D0, C::kLetter},       // Hebrew alef
      {0x0628, C::kLetter},       // Arabic beh
      {0x0663, C::kDigit},        // Arabic-Indic three
      {0x0915, C::kLetter},       // Devanagari ka
      {0x0966, C::kDigit},        // Devanagari zero
      {0x4E2D, C::kIdeographic},  // 中
      {0x20000, C::kIdeographic},  // CJK extension B
      {0x3042, C::kIdeographic},  // Hiragana a
      {0x30AB, C::kKatakana},     // Katakana ka
      {0x30FC, C::kKatakana},     // prolonged sound mark
      {0xD55C, C::kLetter},       // Hangul han
      {0x0301, C::kExtend},       // combining acute
      {0x200D, C::kExtend},       // ZWJ
      {0xFE0F, C::kExtend},       // variation selector 16
      {0xFF10, C::kDigit},        // fullwidth zero
      {0xFF21, C::kLetter},       // fullwidth A
      {0x1F600, C::kPictographic},  // emoji
      {0x00A9, C::kPictographic},   // copyright sign
      {0x00B1, C::kSeparator},      // plus-minus: not pictographic
      {0x212B, C::kLetterlike},     // angstrom sign
      {0xFF1A, C::kColon},          // fullwidth colon
      {0x3000, C::kSeparator},    // ideographic space
      {0x3001, C::kSeparator},    // ideographic comma
      {0x00A0, C::kSeparator},    // no-break space
      {0xFEFF, C::kSeparator},    // byte order mark
      {kReplacementChar, C::kSeparator},
      {0xE000, C::kSeparator},    // private use
      {0x2019, C::kMidNumLet},    // right single quotation mark
      {0x00B7, C::kMidLetter},    // middle dot
      {0x203F, C::kExtendNumLet},  // undertie
  };
  for (const auto &[cp, cls] : cases) {
    EXPECT_EQ(classify(cp), cls) << std::hex << static_cast<uint32_t>(cp);
  }
}

TEST(UnicodeTest, ClassifiesOutOfRangeAsSeparator) {
  EXPECT_EQ(classify(0x110000), C::kSeparator);
  EXPECT_EQ(classify(0xFFFFFFFF), C::kSeparator);
}

TEST(UnicodeTest, FoldsAsciiAndLatin) {
  const std::pair<char32_t, char32_t> cases[] = {
      {U'A', U'a'},     {U'Z', U'z'},     {U'a', U'a'},     {U'0', U'0'},
      {0x00C0, 0x00E0},  // À
      {0x00D6, 0x00F6},  // Ö
      {0x00DE, 0x00FE},  // Þ
      {0x00D7, 0x00D7},  // × is not a letter
      {0x00DF, 0x00DF},  // ß has no simple lowercase change
      {0x0100, 0x0101},  // Ā
      {0x0101, 0x0101},  // ā
      {0x0141, 0x0142},  // Ł
      {0x017D, 0x017E},  // Ž
      {0x0130, U'i'},    // İ
      {0x0131, 0x0131},  // dotless ı stays
      {0x0178, 0x00FF},  // Ÿ
      {0x017F, U's'},    // long s
      {0x01CD, 0x01CE},  // Ǎ
      {0x1E9E, 0x00DF},  // capital sharp s
      {0x1EA0, 0x1EA1},  // Ạ
      {0xFF21, 0xFF41},  // fullwidth A
  };
  for (const auto &[from, to] : cases) {
    EXPECT_EQ(fold_case(from), to) << std::hex << static_cast<uint32_t>(from);
  }
}

TEST(UnicodeTest, FoldsOtherAlphabets) {
  const std::pair<char32_t, char32_t> cases[] = {
      {0x0391, 0x03B1},  // Α
      {0x03A3, 0x03C3},  // Σ
      {0x03C2, 0x03C3},  // final ς
      {0x0386, 0x03AC},  // Ά
      {0x038F, 0x03CE},  // Ώ
      {0x0416, 0x0436},  // Ж
      {0x0401, 0x0451},  // Ё
      {0x0462, 0x0463},  // Ѣ
      {0x0531, 0x0561},  // Armenian Ayb
      {0x10A0, 0x2D00},  // Georgian An
      {0x10400, 0x10428},  // Deseret long I
  };
  for (const auto &[from, to] : cases) {
    EXPECT_EQ(fold_case(from), to) << std::hex << static_cast<uint32_t>(from);
  }
}

// Folding must be stable: folding a folded character changes nothing.
TEST(UnicodeTest, FoldIsIdempotent) {
  for (char32_t cp = 0; cp <= kMaxCodePoint; cp++) {
    const char32_t once = fold_case(cp);
    ASSERT_EQ(fold_case(once), once) << std::hex << static_cast<uint32_t>(cp);
  }
}

// Folding must not change how text is split: a letter stays a letter, and
// a Letterlike Symbol folds to itself or to a letter.
TEST(UnicodeTest, FoldKeepsCharacterClass) {
  for (char32_t cp = 0; cp <= kMaxCodePoint; cp++) {
    const CharClass folded = classify(fold_case(cp));
    if (classify(cp) == CharClass::kLetterlike &&
        folded == CharClass::kLetter) {
      continue;
    }
    ASSERT_EQ(folded, classify(cp)) << std::hex << static_cast<uint32_t>(cp);
  }
}

// Folding never produces a surrogate or an out-of-range value.
TEST(UnicodeTest, FoldStaysInRange) {
  for (char32_t cp = 0; cp <= kMaxCodePoint; cp++) {
    const char32_t f = fold_case(cp);
    ASSERT_LE(f, kMaxCodePoint) << std::hex << static_cast<uint32_t>(cp);
    if (cp < 0xD800 || cp > 0xDFFF) {
      ASSERT_FALSE(f >= 0xD800 && f <= 0xDFFF) << std::hex << static_cast<uint32_t>(cp);
    }
  }
}

}  // namespace
}  // namespace vts::analysis

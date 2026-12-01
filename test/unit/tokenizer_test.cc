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

#include "analysis/tokenizer.h"

#include <gtest/gtest.h>

#include <random>
#include <string>
#include <vector>

#include "analysis/unicode.h"
#include "test_util.h"

namespace vts::analysis {
namespace {

using test::consecutive;
using test::is_valid_utf8;
using test::terms;
using test::Tok;
using test::tokenize;
using Terms = std::vector<std::string>;

class UnicodeTokenizerTest : public testing::Test {
 protected:
  Terms split(std::string_view text) {
    return terms(tokenize(tokenizer_, text));
  }
  UnicodeTokenizer tokenizer_;
};

TEST_F(UnicodeTokenizerTest, EmptyAndPunctuationOnly) {
  EXPECT_TRUE(split("").empty());
  EXPECT_TRUE(split("   \t\n").empty());
  EXPECT_TRUE(split("!!! ,,, ... --- '' :: ;;").empty());
}

TEST_F(UnicodeTokenizerTest, WordsAndPositions) {
  EXPECT_EQ(tokenize(tokenizer_, "Hello, world!"),
            consecutive({"Hello", "world"}));
  EXPECT_EQ(tokenize(tokenizer_, "  one two\tthree\nfour  "),
            consecutive({"one", "two", "three", "four"}));
}

TEST_F(UnicodeTokenizerTest, Apostrophes) {
  EXPECT_EQ(split("don't stop"), (Terms{"don't", "stop"}));
  EXPECT_EQ(split("rock'n'roll"), (Terms{"rock'n'roll"}));
  EXPECT_EQ(split("dogs' bowls"), (Terms{"dogs", "bowls"}));
  EXPECT_EQ(split("'quoted'"), (Terms{"quoted"}));
  EXPECT_EQ(split("don\xE2\x80\x99t"), (Terms{"don\xE2\x80\x99t"}));  // ’
}

TEST_F(UnicodeTokenizerTest, Periods) {
  EXPECT_EQ(split("e.g. this"), (Terms{"e.g", "this"}));
  EXPECT_EQ(split("U.S.A."), (Terms{"U.S.A"}));
  EXPECT_EQ(split("end. Next"), (Terms{"end", "Next"}));
  EXPECT_EQ(split("www.example.com"), (Terms{"www.example.com"}));
  EXPECT_EQ(split("a..b"), (Terms{"a", "b"}));
}

TEST_F(UnicodeTokenizerTest, Numbers) {
  EXPECT_EQ(split("3.14 and 1,000,000"), (Terms{"3.14", "and", "1,000,000"}));
  EXPECT_EQ(split("1."), (Terms{"1"}));
  EXPECT_EQ(split("1;2"), (Terms{"1;2"}));
  EXPECT_EQ(split("abc123 x9"), (Terms{"abc123", "x9"}));
  EXPECT_EQ(split("v1.2"), (Terms{"v1.2"}));
  // Commas and semicolons join digits only.
  EXPECT_EQ(split("a,b;c"), (Terms{"a", "b", "c"}));
  // A period between a letter and a digit does not join.
  EXPECT_EQ(split("a.1"), (Terms{"a", "1"}));
}

TEST_F(UnicodeTokenizerTest, HyphensColonsAndSlashesSplit) {
  EXPECT_EQ(split("state-of-the-art"),
            (Terms{"state", "of", "the", "art"}));
  EXPECT_EQ(split("a:b"), (Terms{"a", "b"}));
  EXPECT_EQ(split("and/or"), (Terms{"and", "or"}));
}

TEST_F(UnicodeTokenizerTest, Underscores) {
  EXPECT_EQ(split("snake_case __init__"), (Terms{"snake_case", "__init__"}));
  EXPECT_EQ(split("a _ b"), (Terms{"a", "b"}));  // a lone '_' is dropped
  EXPECT_EQ(split("___"), Terms{});
}

TEST_F(UnicodeTokenizerTest, CjkIdeographsAreSingleTokens) {
  EXPECT_EQ(tokenize(tokenizer_, "机器学习"),
            consecutive({"机", "器", "学", "习"}));
  EXPECT_EQ(tokenize(tokenizer_, "abc机器def"),
            consecutive({"abc", "机", "器", "def"}));
  EXPECT_EQ(split("中文，测试。"), (Terms{"中", "文", "测", "试"}));
}

TEST_F(UnicodeTokenizerTest, Kana) {
  // Each Hiragana character is a token; Katakana runs are one token.
  EXPECT_EQ(split("ひらがな"), (Terms{"ひ", "ら", "が", "な"}));
  EXPECT_EQ(split("カタカナ"), (Terms{"カタカナ"}));
  EXPECT_EQ(split("コーヒー"), (Terms{"コーヒー"}));
  EXPECT_EQ(split("カタカナabc"), (Terms{"カタカナ", "abc"}));
}

TEST_F(UnicodeTokenizerTest, OtherScripts) {
  EXPECT_EQ(split("한국어 텍스트"), (Terms{"한국어", "텍스트"}));
  EXPECT_EQ(split("Привет, мир!"), (Terms{"Привет", "мир"}));
  EXPECT_EQ(split("Γειά σου"), (Terms{"Γειά", "σου"}));
  EXPECT_EQ(split("مرحبا بالعالم"), (Terms{"مرحبا", "بالعالم"}));
  EXPECT_EQ(split("שלום עולם"), (Terms{"שלום", "עולם"}));
  EXPECT_EQ(split("नमस्ते दुनिया"), (Terms{"नमस्ते", "दुनिया"}));
}

TEST_F(UnicodeTokenizerTest, CombiningMarks) {
  // e + combining acute stays one token, mark included.
  EXPECT_EQ(split("cafe\xCC\x81 bar"), (Terms{"cafe\xCC\x81", "bar"}));
  // A mark with no base is dropped.
  EXPECT_EQ(split("\xCC\x81" "abc"), (Terms{"abc"}));
  // A mark after an ideograph belongs to it.
  EXPECT_EQ(split("中\xCC\x81文"), (Terms{"中\xCC\x81", "文"}));
  // Soft hyphen and ZWJ stay inside a word.
  EXPECT_EQ(split("co\xC2\xAD" "op"), (Terms{"co\xC2\xAD" "op"}));
}

TEST_F(UnicodeTokenizerTest, EmojiAndSymbolsSplit) {
  EXPECT_EQ(split("hi\xF0\x9F\x98\x80there"), (Terms{"hi", "there"}));
  EXPECT_EQ(split("5\xE2\x82\xAC price"), (Terms{"5", "price"}));
}

TEST_F(UnicodeTokenizerTest, MalformedBytesSplitAndNeverAppear) {
  EXPECT_EQ(split("ab\xFF" "cd"), (Terms{"ab", "cd"}));
  EXPECT_EQ(split("ab\xC3" "cd"), (Terms{"ab", "cd"}));
  EXPECT_EQ(split("\xED\xA0\x80word"), (Terms{"word"}));
}

TEST_F(UnicodeTokenizerTest, TokensAreSlicesOfTheInput) {
  const std::string text = "slices of input";
  tokenizer_.tokenize(text, [&](const Token &t) {
    EXPECT_GE(t.term.data(), text.data());
    EXPECT_LE(t.term.data() + t.term.size(), text.data() + text.size());
  });
}

TEST_F(UnicodeTokenizerTest, LargeInput) {
  std::string text;
  for (int i = 0; i < 200000; i++) text += "word ";
  const std::vector<Tok> tokens = tokenize(tokenizer_, text);
  ASSERT_EQ(tokens.size(), 200000u);
  EXPECT_EQ(tokens.back().position, 199999u);
}

// Random bytes: every token is valid, non-empty UTF-8 without whitespace,
// and positions count up from 0 without gaps.
TEST_F(UnicodeTokenizerTest, RandomInputInvariants) {
  std::mt19937 rng(12345);
  std::uniform_int_distribution<int> byte(0, 255);
  for (int round = 0; round < 2000; round++) {
    std::string text(static_cast<size_t>(rng() % 64), '\0');
    for (char &c : text) c = static_cast<char>(byte(rng));
    uint32_t expected = 0;
    tokenizer_.tokenize(text, [&](const Token &t) {
      ASSERT_FALSE(t.term.empty());
      ASSERT_TRUE(is_valid_utf8(t.term)) << testing::PrintToString(text);
      ASSERT_EQ(t.position, expected++);
      for (size_t pos = 0; pos < t.term.size();) {
        ASSERT_NE(classify(decode_utf8(t.term, &pos)), CharClass::kSeparator)
            << testing::PrintToString(text);
      }
    });
  }
}

TEST(WhitespaceTokenizerTest, SplitsOnWhitespaceOnly) {
  WhitespaceTokenizer tokenizer;
  EXPECT_EQ(tokenize(tokenizer, "Hello, world!  a\tb\nc"),
            consecutive({"Hello,", "world!", "a", "b", "c"}));
  EXPECT_TRUE(tokenize(tokenizer, "").empty());
  EXPECT_TRUE(tokenize(tokenizer, " \t\r\n").empty());
}

TEST(WhitespaceTokenizerTest, UnicodeSpaces) {
  WhitespaceTokenizer tokenizer;
  // no-break space, ideographic space, em space, line separator
  EXPECT_EQ(terms(tokenize(tokenizer, "a\xC2\xA0" "b\xE3\x80\x80" "c\xE2\x80\x83"
                                      "d\xE2\x80\xA8" "e")),
            (Terms{"a", "b", "c", "d", "e"}));
}

TEST(WhitespaceTokenizerTest, MalformedBytesBecomeReplacementCharacter) {
  WhitespaceTokenizer tokenizer;
  EXPECT_EQ(terms(tokenize(tokenizer, "a\xFF" "b")),
            (Terms{"a\xEF\xBF\xBD" "b"}));
}

TEST(NgramTokenizerTest, Bigrams) {
  NgramTokenizer tokenizer(2);
  EXPECT_EQ(tokenize(tokenizer, "abcd"), consecutive({"ab", "bc", "cd"}));
  EXPECT_EQ(tokenize(tokenizer, "ab cd"), consecutive({"ab", "cd"}));
  EXPECT_EQ(tokenize(tokenizer, "机器学习"),
            consecutive({"机器", "器学", "学习"}));
}

TEST(NgramTokenizerTest, ShortRunsAreKeptWhole) {
  NgramTokenizer tokenizer(3);
  EXPECT_EQ(tokenize(tokenizer, "ab abc abcd"),
            consecutive({"ab", "abc", "abc", "bcd"}));
}

TEST(NgramTokenizerTest, Unigrams) {
  NgramTokenizer tokenizer(1);
  EXPECT_EQ(tokenize(tokenizer, "abc"), consecutive({"a", "b", "c"}));
}

TEST(NgramTokenizerTest, PunctuationEndsRuns) {
  NgramTokenizer tokenizer(2);
  EXPECT_EQ(terms(tokenize(tokenizer, "ab,cd.ef'gh_ij")),
            (Terms{"ab", "cd", "ef", "gh", "ij"}));
}

TEST(NgramTokenizerTest, CombiningMarksStayWithTheirCharacter) {
  NgramTokenizer tokenizer(2);
  EXPECT_EQ(terms(tokenize(tokenizer, "e\xCC\x81xy")),
            (Terms{"e\xCC\x81x", "xy"}));
  // A mark at the start of a run has no base and is dropped.
  EXPECT_EQ(terms(tokenize(tokenizer, " \xCC\x81xy")), (Terms{"xy"}));
}

TEST(NgramTokenizerTest, RandomInputInvariants) {
  std::mt19937 rng(54321);
  std::uniform_int_distribution<int> byte(0, 255);
  for (uint32_t n = 1; n <= 4; n++) {
    NgramTokenizer tokenizer(n);
    for (int round = 0; round < 500; round++) {
      std::string text(static_cast<size_t>(rng() % 48), '\0');
      for (char &c : text) c = static_cast<char>(byte(rng));
      uint32_t expected = 0;
      tokenizer.tokenize(text, [&](const Token &t) {
        ASSERT_FALSE(t.term.empty());
        ASSERT_TRUE(is_valid_utf8(t.term));
        ASSERT_EQ(t.position, expected++);
      });
    }
  }
}

// Version 2 joins letters across colons and makes pictographs and
// Letterlike letters tokens, as Lucene's StandardTokenizer does (expected
// tokens checked against Lucene 10.5). Version 1 is unchanged.
TEST(UnicodeTokenizerVersionTest, Version2FollowsUax29) {
  const std::string text =
      "LDL:HDL ratio a: b 12:30 \xC2\xA9 2013 Elsevier\xE2\x84\xA2 "
      "3.3 \xE2\x84\xAB";
  EXPECT_EQ(terms(tokenize(UnicodeTokenizer(2), text)),
            (Terms{"LDL:HDL", "ratio", "a", "b", "12", "30", "\xC2\xA9",
                   "2013", "Elsevier", "\xE2\x84\xA2", "3.3",
                   "\xE2\x84\xAB"}));
  EXPECT_EQ(terms(tokenize(UnicodeTokenizer(1), text)),
            (Terms{"LDL", "HDL", "ratio", "a", "b", "12", "30", "2013",
                   "Elsevier", "3.3"}));
  // An emoji with a variation selector stays one token.
  EXPECT_EQ(terms(tokenize(UnicodeTokenizer(2),
                           "x\xE2\x9D\xA4\xEF\xB8\x8Fy")),
            (Terms{"x", "\xE2\x9D\xA4\xEF\xB8\x8F", "y"}));
  // A colon at either end of a word does not join.
  EXPECT_EQ(terms(tokenize(UnicodeTokenizer(2), ":a b: :c:")),
            (Terms{"a", "b", "c"}));
}

}  // namespace
}  // namespace vts::analysis

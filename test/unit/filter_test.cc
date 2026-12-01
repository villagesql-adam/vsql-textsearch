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

#include "analysis/token_filter.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace vts::analysis {
namespace {

// Applies filter to term; returns the result, or "<dropped>".
std::string run(const TokenFilter &filter, std::string term) {
  return filter.apply(&term) ? term : std::string("<dropped>");
}

// Pairs as Lucene's PorterStemFilter stems them (checked against Lucene
// 10.5): the reference C stemmer's departures from Snowball's porter.
TEST(PorterCFilterTest, StemsAsLucene) {
  const PorterCFilter f;
  const std::vector<std::pair<std::string, std::string>> pairs = {
      {"vs", "vs"},          {"us", "us"},
      {"es", "es"},          {"s", "s"},
      {"assembly", "assembl"}, {"pathology", "patholog"},
      {"possibly", "possibl"}, {"caresses", "caress"},
      {"ponies", "poni"},    {"running", "run"},
      {"generalization", "gener"}, {"generously", "gener"},
      {"house", "hous"},     {"elsevier", "elsevi"},
      // Non-ASCII characters count as one consonant each, as in Java.
      {"li\xC3\xA9" "e", "li\xC3\xA9" "e"},
  };
  for (const auto &[word, stem] : pairs) {
    std::string t = word;
    EXPECT_TRUE(f.apply(&t));
    EXPECT_EQ(t, stem) << word;
  }
}

TEST(PossessiveFilterTest, RemovesApostropheS) {
  const PossessiveFilter f;
  auto apply = [&](std::string t) {
    EXPECT_TRUE(f.apply(&t));
    return t;
  };
  EXPECT_EQ(apply("john's"), "john");
  EXPECT_EQ(apply("JOHN'S"), "JOHN");
  EXPECT_EQ(apply("mary\xE2\x80\x99s"), "mary");
  EXPECT_EQ(apply("mary\xEF\xBC\x87s"), "mary");
  EXPECT_EQ(apply("'s"), "");
  EXPECT_EQ(apply("s"), "s");
  EXPECT_EQ(apply("cats"), "cats");
  EXPECT_EQ(apply("aren't"), "aren't");
  EXPECT_EQ(apply("x's's"), "x's");
}

TEST(LowercaseFilterTest, Ascii) {
  LowercaseFilter f;
  EXPECT_EQ(run(f, "HeLLo"), "hello");
  EXPECT_EQ(run(f, "already lower 123"), "already lower 123");
  EXPECT_EQ(run(f, ""), "");
}

TEST(LowercaseFilterTest, NonAscii) {
  LowercaseFilter f;
  EXPECT_EQ(run(f, "ÀÉÎÕÜ"), "àéîõü");
  EXPECT_EQ(run(f, "ÅngSTRÖM"), "ångström");
  EXPECT_EQ(run(f, "ΣΟΦΙΑ"), "σοφια");
  EXPECT_EQ(run(f, "МОСКВА"), "москва");
  EXPECT_EQ(run(f, "İSTANBUL"), "istanbul");
  EXPECT_EQ(run(f, "Straße"), "straße");
  EXPECT_EQ(run(f, "ＡＢＣ"), "ａｂｃ");
  // Scripts without case are unchanged.
  EXPECT_EQ(run(f, "机器学习"), "机器学习");
}

TEST(LowercaseFilterTest, MixedAsciiPrefixIsFoldedOnce) {
  // The ASCII fast path folds the prefix before it meets the first non-ASCII
  // character; the slow path then folds the whole term again.
  LowercaseFilter f;
  EXPECT_EQ(run(f, "ABCÉDF"), "abcédf");
}

TEST(LengthFilterTest, CountsCodePoints) {
  LengthFilter f(2, 3);
  EXPECT_EQ(run(f, "a"), "<dropped>");
  EXPECT_EQ(run(f, "ab"), "ab");
  EXPECT_EQ(run(f, "abc"), "abc");
  EXPECT_EQ(run(f, "abcd"), "<dropped>");
  // Two code points, four bytes.
  EXPECT_EQ(run(f, "ää"), "ää");
  EXPECT_EQ(run(f, "机器学"), "机器学");
  EXPECT_EQ(run(f, "机器学习"), "<dropped>");
}

TEST(StopwordFilterTest, DropsListedWordsOnly) {
  StopwordFilter f(std::make_shared<StopwordList>(
      std::vector<std::string>{"the", "a"}));
  EXPECT_EQ(run(f, "the"), "<dropped>");
  EXPECT_EQ(run(f, "a"), "<dropped>");
  EXPECT_EQ(run(f, "then"), "then");
  EXPECT_EQ(run(f, "an"), "an");
  // Matching is exact; case folding is the lowercase filter's job.
  EXPECT_EQ(run(f, "The"), "The");
}

TEST(SnowballFilterTest, StemsWithTheGivenLanguage) {
  SnowballFilter english(*SnowballStemmer::find("english"));
  EXPECT_EQ(run(english, "running"), "run");
  EXPECT_EQ(run(english, "ponies"), "poni");
  EXPECT_EQ(run(english, "databases"), "databas");

  SnowballFilter german(*SnowballStemmer::find("german"));
  EXPECT_EQ(run(german, "häuser"), "haus");
}

}  // namespace
}  // namespace vts::analysis

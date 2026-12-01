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

#include "analysis/analyzer_spec.h"

#include <gtest/gtest.h>

#include <string>

namespace vts::analysis {
namespace {

constexpr const char kEnglish[] =
    "english@1: unicode@1 | lowercase@1 | length@1(1,255) | "
    "stopwords@1(english) | snowball@1(english)";

TEST(AnalyzerSpecTest, ParsesCanonicalForm) {
  std::string error;
  const auto spec = AnalyzerSpec::parse(kEnglish, &error);
  ASSERT_TRUE(spec.has_value()) << error;
  EXPECT_EQ(spec->name, "english");
  EXPECT_EQ(spec->version, 1u);
  EXPECT_EQ(spec->tokenizer, (ComponentSpec{"unicode", 1, {}}));
  ASSERT_EQ(spec->filters.size(), 4u);
  EXPECT_EQ(spec->filters[0], (ComponentSpec{"lowercase", 1, {}}));
  EXPECT_EQ(spec->filters[1], (ComponentSpec{"length", 1, {"1", "255"}}));
  EXPECT_EQ(spec->filters[2], (ComponentSpec{"stopwords", 1, {"english"}}));
  EXPECT_EQ(spec->filters[3], (ComponentSpec{"snowball", 1, {"english"}}));
}

TEST(AnalyzerSpecTest, RoundTrips) {
  std::string error;
  const auto spec = AnalyzerSpec::parse(kEnglish, &error);
  ASSERT_TRUE(spec.has_value()) << error;
  EXPECT_EQ(spec->to_string(), kEnglish);
  const auto again = AnalyzerSpec::parse(spec->to_string(), &error);
  ASSERT_TRUE(again.has_value()) << error;
  EXPECT_EQ(*again, *spec);
}

TEST(AnalyzerSpecTest, TokenizerOnly) {
  std::string error;
  const auto spec = AnalyzerSpec::parse("raw@3: whitespace@1", &error);
  ASSERT_TRUE(spec.has_value()) << error;
  EXPECT_EQ(spec->version, 3u);
  EXPECT_TRUE(spec->filters.empty());
  EXPECT_EQ(spec->to_string(), "raw@3: whitespace@1");
}

TEST(AnalyzerSpecTest, AcceptsSpacesAndNormalizesThem) {
  std::string error;
  const auto spec = AnalyzerSpec::parse(
      "  x @ 1 :unicode@1|lowercase @1 |  length@1( 1 , 255 )  ", &error);
  ASSERT_TRUE(spec.has_value()) << error;
  EXPECT_EQ(spec->to_string(),
            "x@1: unicode@1 | lowercase@1 | length@1(1,255)");
}

TEST(AnalyzerSpecTest, ArgumentCharacters) {
  std::string error;
  const auto spec =
      AnalyzerSpec::parse("x@1: unicode@1 | f@2(A-z_0.9)", &error);
  ASSERT_TRUE(spec.has_value()) << error;
  EXPECT_EQ(spec->filters[0].args, std::vector<std::string>{"A-z_0.9"});
}

TEST(AnalyzerSpecTest, RejectsMalformedSpecs) {
  const char *cases[] = {
      "",
      "english",                         // no ':'
      "x@1",                             // no ':'
      ": unicode@1",                     // no analyzer name
      "x: unicode@1",                    // no analyzer version
      "x@0: unicode@1",                  // version 0
      "x@-1: unicode@1",                 // negative version
      "x@1a: unicode@1",                 // trailing characters
      "x@99999999999: unicode@1",        // version overflow
      "X@1: unicode@1",                  // uppercase name
      "x y@1: unicode@1",                // space in name
      "x@1:",                            // no tokenizer
      "x@1: unicode",                    // no component version
      "x@1: unicode@1 |",                // empty filter
      "x@1: | lowercase@1",              // empty tokenizer
      "x@1: unicode@1 || lowercase@1",   // empty filter
      "x@1: length@1(1,",                // missing ')'
      "x@1: length@1()",                 // empty argument list
      "x@1: length@1(1,,2)",             // empty argument
      "x@1: length@1(a b)",              // space inside an argument
      "x@1: length@1(a)b",               // text after ')'
      "x@1: length@1(a)(b)",             // two argument lists
      "x@1: unicode@1)",                 // stray ')'
      "x@1: f@1(a|b)",                   // '|' inside an argument
  };
  for (const char *text : cases) {
    std::string error;
    EXPECT_FALSE(AnalyzerSpec::parse(text, &error).has_value()) << text;
    EXPECT_FALSE(error.empty()) << text;
  }
}

TEST(AnalyzerSpecTest, ComponentToString) {
  EXPECT_EQ((ComponentSpec{"lowercase", 1, {}}).to_string(), "lowercase@1");
  EXPECT_EQ((ComponentSpec{"ngram", 2, {"3"}}).to_string(), "ngram@2(3)");
  EXPECT_EQ((ComponentSpec{"length", 1, {"1", "255"}}).to_string(),
            "length@1(1,255)");
}

TEST(AnalyzerSpecTest, EqualityComparesEverything) {
  std::string error;
  const auto a = AnalyzerSpec::parse("x@1: unicode@1 | lowercase@1", &error);
  const auto b = AnalyzerSpec::parse("x@1: unicode@1 | lowercase@2", &error);
  const auto c = AnalyzerSpec::parse("x@2: unicode@1 | lowercase@1", &error);
  const auto d = AnalyzerSpec::parse("x@1: unicode@1", &error);
  ASSERT_TRUE(a && b && c && d);
  EXPECT_NE(*a, *b);
  EXPECT_NE(*a, *c);
  EXPECT_NE(*a, *d);
  EXPECT_EQ(*a, *AnalyzerSpec::parse(a->to_string(), &error));
}

}  // namespace
}  // namespace vts::analysis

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

#include "analysis/stopwords.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "analysis/snowball_stemmer.h"
#include "analysis/token_filter.h"

namespace vts::analysis {
namespace {

TEST(StopwordListTest, BuiltinNames) {
  const std::vector<std::string_view> expected = {
      "danish",     "dutch",   "english", "finnish",        "french",
      "german",     "hungarian", "italian", "lucene_english", "nepali",
      "norwegian",  "portuguese", "russian", "spanish",       "swedish",
      "turkish"};
  EXPECT_EQ(StopwordList::builtin_names(), expected);
}

TEST(StopwordListTest, LuceneEnglishContents) {
  const auto list = StopwordList::builtin("lucene_english");
  ASSERT_NE(list, nullptr);
  EXPECT_EQ(list->size(), 33u);  // Lucene ENGLISH_STOP_WORDS_SET
  for (const char *w : {"a", "into", "such", "their", "will", "with"}) {
    EXPECT_TRUE(list->contains(w)) << w;
  }
  for (const char *w : {"i", "my", "he", "from", "have"}) {
    EXPECT_FALSE(list->contains(w)) << w;
  }
}

TEST(StopwordListTest, EnglishContents) {
  const auto english = StopwordList::builtin("english");
  ASSERT_NE(english, nullptr);
  EXPECT_EQ(english->size(), 127u);  // PostgreSQL english.stop
  for (const char *w : {"the", "and", "of", "a", "i", "yourselves"}) {
    EXPECT_TRUE(english->contains(w)) << w;
  }
  for (const char *w : {"database", "The", "", "the "}) {
    EXPECT_FALSE(english->contains(w)) << w;
  }
}

TEST(StopwordListTest, UnknownBuiltin) {
  EXPECT_EQ(StopwordList::builtin("klingon"), nullptr);
  EXPECT_EQ(StopwordList::builtin(""), nullptr);
}

TEST(StopwordListTest, BuiltinIsLoadedOnce) {
  EXPECT_EQ(StopwordList::builtin("german"), StopwordList::builtin("german"));
}

// Stopword filters run after the lowercase filter, so every built-in word
// must already be lowercase, and each list but Lucene's must match a
// Snowball language.
TEST(StopwordListTest, BuiltinListsAreLowercaseAndNonEmpty) {
  LowercaseFilter lowercase;
  for (std::string_view name : StopwordList::builtin_names()) {
    const auto list = StopwordList::builtin(name);
    ASSERT_NE(list, nullptr) << name;
    EXPECT_GT(list->size(), 10u) << name;
    if (name != "lucene_english") {
      EXPECT_NE(SnowballStemmer::find(name), nullptr) << name;
    }
    for (const std::string &word : list->words()) {
      std::string folded = word;
      lowercase.apply(&folded);
      EXPECT_EQ(folded, word) << name;
      EXPECT_EQ(word.find_first_of(" \t\r\n"), std::string::npos) << name;
    }
  }
}

TEST(StopwordListTest, ParseFileFormat) {
  const StopwordList list = StopwordList::parse("a\n\n  b  \r\nc\r\n\n");
  EXPECT_EQ(list.size(), 3u);
  EXPECT_TRUE(list.contains("a"));
  EXPECT_TRUE(list.contains("b"));
  EXPECT_TRUE(list.contains("c"));
  EXPECT_FALSE(list.contains(""));
  EXPECT_EQ(StopwordList::parse("").size(), 0u);
  EXPECT_EQ(StopwordList::parse("last-without-newline").size(), 1u);
}

TEST(StopwordListTest, DuplicatesAndEmptyWordsAreIgnored) {
  const StopwordList list(std::vector<std::string>{"x", "x", "", "y"});
  EXPECT_EQ(list.size(), 2u);
}

}  // namespace
}  // namespace vts::analysis

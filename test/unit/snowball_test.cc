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

#include "analysis/snowball_stemmer.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace vts::analysis {
namespace {

std::string stem(const SnowballStemmer &stemmer, std::string_view word) {
  std::string out;
  stemmer.stem(word, &out);
  return out;
}

// Reads word<TAB>stem pairs sampled from snowball-data (see
// third_party/README.md).
std::vector<std::pair<std::string, std::string>> load_vectors(
    const std::string &language) {
  std::ifstream in(std::string(VTS_TEST_DATA_DIR) + "/stem_" + language +
                   ".tsv");
  std::vector<std::pair<std::string, std::string>> vectors;
  std::string line;
  while (std::getline(in, line)) {
    const size_t tab = line.find('\t');
    if (tab == std::string::npos) continue;
    vectors.emplace_back(line.substr(0, tab), line.substr(tab + 1));
  }
  return vectors;
}

TEST(SnowballStemmerTest, ListsAllLanguagesSorted) {
  const std::vector<std::string_view> languages = SnowballStemmer::languages();
  EXPECT_EQ(languages.size(), 33u);
  EXPECT_TRUE(std::is_sorted(languages.begin(), languages.end()));
  for (std::string_view language : languages) {
    const SnowballStemmer *stemmer = SnowballStemmer::find(language);
    ASSERT_NE(stemmer, nullptr) << language;
    EXPECT_EQ(stemmer->language(), language);
  }
}

TEST(SnowballStemmerTest, UnknownLanguages) {
  EXPECT_EQ(SnowballStemmer::find(""), nullptr);
  EXPECT_EQ(SnowballStemmer::find("klingon"), nullptr);
  EXPECT_EQ(SnowballStemmer::find("English"), nullptr);  // names are lowercase
  EXPECT_EQ(SnowballStemmer::find("lovins"), nullptr);   // nonstandard, omitted
}

TEST(SnowballStemmerTest, FindReturnsTheSameObject) {
  EXPECT_EQ(SnowballStemmer::find("english"), SnowballStemmer::find("english"));
}

class SnowballVectorTest : public testing::TestWithParam<std::string> {};

// Each language's sample of Snowball's reference vocabulary must stem
// exactly as Snowball's reference output says.
TEST_P(SnowballVectorTest, MatchesReferenceOutput) {
  const SnowballStemmer *stemmer = SnowballStemmer::find(GetParam());
  ASSERT_NE(stemmer, nullptr);
  const auto vectors = load_vectors(GetParam());
  ASSERT_GE(vectors.size(), 200u) << "missing test data for " << GetParam();
  for (const auto &[word, expected] : vectors) {
    EXPECT_EQ(stem(*stemmer, word), expected) << GetParam() << ": " << word;
  }
}

INSTANTIATE_TEST_SUITE_P(Languages, SnowballVectorTest,
                         testing::Values("english", "french", "german",
                                         "russian", "spanish", "swedish"));

TEST(SnowballStemmerTest, EveryLanguageHandlesEdgeCases) {
  const std::string long_word(10000, 'a');
  for (std::string_view language : SnowballStemmer::languages()) {
    const SnowballStemmer &stemmer = *SnowballStemmer::find(language);
    EXPECT_EQ(stem(stemmer, ""), "") << language;
    EXPECT_FALSE(stem(stemmer, "test").empty()) << language;
    EXPECT_FALSE(stem(stemmer, long_word).empty()) << language;
  }
}

// Stemmer state is per thread; concurrent use must give the same results as
// sequential use.
TEST(SnowballStemmerTest, ConcurrentUse) {
  const auto vectors = load_vectors("english");
  ASSERT_FALSE(vectors.empty());
  const SnowballStemmer &english = *SnowballStemmer::find("english");
  const SnowballStemmer &german = *SnowballStemmer::find("german");

  std::vector<std::thread> threads;
  std::vector<int> failures(8, 0);
  for (int t = 0; t < 8; t++) {
    threads.emplace_back([&, t] {
      for (int round = 0; round < 20; round++) {
        for (const auto &[word, expected] : vectors) {
          if (stem(english, word) != expected) failures[t]++;
          stem(german, word);  // interleave a second language's state
        }
      }
    });
  }
  for (std::thread &thread : threads) thread.join();
  for (int t = 0; t < 8; t++) EXPECT_EQ(failures[t], 0) << "thread " << t;
}

}  // namespace
}  // namespace vts::analysis

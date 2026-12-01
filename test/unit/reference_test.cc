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

#include "query/reference.h"

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace vts::query {
namespace {

using analysis::Analyzer;

class ReferenceTest : public testing::Test {
 protected:
  void SetUp() override {
    std::string error;
    simple_ = Analyzer::create("simple", &error);
    english_ = Analyzer::create("english", &error);
    ASSERT_NE(simple_, nullptr);
    ASSERT_NE(english_, nullptr);
    fox_ = DocumentTerms::analyze(
        *simple_, "the quick brown fox jumps over the lazy dog");
  }

  bool match(const Analyzer &analyzer, std::string_view query,
             const DocumentTerms &doc) {
    std::string error;
    const auto q = BooleanQuery::parse(analyzer, query, &error);
    EXPECT_TRUE(q.has_value()) << query << ": " << error;
    return q && matches(*q, doc);
  }
  bool fox(std::string_view query) { return match(*simple_, query, fox_); }

  std::unique_ptr<Analyzer> simple_;
  std::unique_ptr<Analyzer> english_;
  DocumentTerms fox_;  // the quick brown fox jumps over the lazy dog
};

TEST_F(ReferenceTest, Terms) {
  EXPECT_TRUE(fox("quick & fox"));
  EXPECT_FALSE(fox("quick & cat"));
  EXPECT_TRUE(fox("cat | dog"));
  EXPECT_FALSE(fox("cat | cow"));
  EXPECT_TRUE(fox("!cat"));
  EXPECT_FALSE(fox("!dog"));
  EXPECT_TRUE(fox("fox & !(cat | cow)"));
}

TEST_F(ReferenceTest, Phrases) {
  EXPECT_TRUE(fox("\"quick brown\""));
  EXPECT_FALSE(fox("\"brown quick\""));
  EXPECT_TRUE(fox("quick <2> fox"));
  EXPECT_FALSE(fox("quick <-> fox"));
  EXPECT_TRUE(fox("the <-> lazy"));  // second "the"
  EXPECT_TRUE(fox("the <-> quick"));  // first "the"
  EXPECT_TRUE(fox("\"jumps over the lazy dog\""));
  EXPECT_FALSE(fox("\"jumps over a lazy dog\""));
}

TEST_F(ReferenceTest, Prefixes) {
  EXPECT_TRUE(fox("qui*"));
  EXPECT_FALSE(fox("qa*"));
  EXPECT_TRUE(fox("lazy <-> do*"));
  EXPECT_FALSE(fox("lazy <-> ca*"));
  EXPECT_TRUE(fox("j* & !k*"));
}

TEST_F(ReferenceTest, StopwordGapsMustMatch) {
  // 'cat' <3> 'box': the stopwords' positions are part of the phrase.
  const DocumentTerms exact =
      DocumentTerms::analyze(*english_, "cat in the box thinking");
  const DocumentTerms shorter = DocumentTerms::analyze(*english_, "cat in box");
  EXPECT_TRUE(match(*english_, "\"cat in the box\"", exact));
  EXPECT_FALSE(match(*english_, "\"cat in the box\"", shorter));
}

TEST_F(ReferenceTest, ZeroDistance) {
  DocumentTerms doc;
  doc.add("a", 5);
  doc.add("b", 5);
  doc.add("c", 6);
  EXPECT_TRUE(match(*simple_, "a <0> b", doc));
  EXPECT_TRUE(match(*simple_, "b <-> c", doc));
  EXPECT_FALSE(match(*simple_, "a <0> c", doc));
}

TEST_F(ReferenceTest, EmptyQueryMatchesNothing) {
  EXPECT_FALSE(match(*english_, "the", fox_));
  EXPECT_FALSE(match(*english_, "", fox_));
}

TEST_F(ReferenceTest, DocumentTermsLookups) {
  DocumentTerms doc;
  doc.add("data", 3);
  doc.add("database", 1);
  doc.add("data", 0);
  doc.add("dog", 2);
  ASSERT_NE(doc.positions("data"), nullptr);
  EXPECT_EQ(*doc.positions("data"), (std::vector<uint32_t>{0, 3}));
  EXPECT_EQ(doc.positions("dat"), nullptr);
  EXPECT_TRUE(doc.has("dat", true));
  EXPECT_FALSE(doc.has("dat", false));
  EXPECT_FALSE(doc.has("e", true));
  EXPECT_EQ(doc.all_positions("data", true), (std::vector<uint32_t>{0, 1, 3}));
  EXPECT_TRUE(doc.has_at("datab", true, 1));
  EXPECT_FALSE(doc.has_at("datab", true, 0));
}

// Random queries over a small vocabulary against random documents:
//  * !q matches exactly the documents q does not;
//  * a query that guarantees a ranking term only matches documents that
//    contain one of its ranking terms.
TEST_F(ReferenceTest, RandomQueryProperties) {
  const std::vector<std::string> words = {"a", "b", "c", "d", "ab", "ba"};
  std::mt19937 rng(777);
  const auto pick = [&](size_t n) { return static_cast<size_t>(rng() % n); };

  std::function<std::string(int)> random_query = [&](int depth) -> std::string {
    const size_t choice = depth <= 0 ? pick(3) : pick(8);
    switch (choice) {
      case 0:
        return words[pick(words.size())];
      case 1:
        return words[pick(words.size())] + "*";
      case 2:
        return words[pick(words.size())] + " <" + std::to_string(pick(3)) +
               "> " + words[pick(words.size())];
      case 3:
        return "!" + random_query(depth - 1);
      case 4:
      case 5:
        return "(" + random_query(depth - 1) + " & " + random_query(depth - 1) +
               ")";
      default:
        return "(" + random_query(depth - 1) + " | " + random_query(depth - 1) +
               ")";
    }
  };

  for (int round = 0; round < 3000; round++) {
    DocumentTerms doc;
    const size_t length = pick(6);
    for (uint32_t pos = 0; pos < length; pos++) {
      doc.add(words[pick(words.size())], pos);
    }
    const std::string text = random_query(3);
    std::string error;
    const auto q = BooleanQuery::parse(*simple_, text, &error);
    ASSERT_TRUE(q.has_value()) << text << ": " << error;
    if (q->empty()) continue;

    const auto negated = BooleanQuery::parse(*simple_, "!(" + text + ")", &error);
    ASSERT_TRUE(negated.has_value()) << text << ": " << error;
    EXPECT_NE(matches(*q, doc), matches(*negated, doc)) << text;

    if (q->guarantees_ranking_term() && matches(*q, doc)) {
      bool has_term = false;
      for (const RankingTerm &t : q->ranking_terms()) {
        has_term = has_term || doc.has(t.term, t.prefix);
      }
      EXPECT_TRUE(has_term) << text;
    }
  }
}

}  // namespace
}  // namespace vts::query

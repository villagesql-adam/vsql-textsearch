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

#include "scoring/bm25.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <limits>

namespace vts::scoring {
namespace {

TEST(Bm25Test, Idf) {
  EXPECT_DOUBLE_EQ(idf(1000, 10), std::log(1.0 + 990.5 / 10.5));
  EXPECT_DOUBLE_EQ(idf(0, 0), std::log(2.0));
  EXPECT_GT(idf(1000, 1000), 0.0);  // a term in every document still counts
  for (uint64_t df = 1; df < 1000; df++) {
    ASSERT_GT(idf(1000, df), idf(1000, df + 1)) << df;
  }
}

TEST(Bm25Test, IdfCapsDocFreqAtDocCount) {
  // The dictionary can count deleted documents not yet merged away.
  EXPECT_DOUBLE_EQ(idf(100, 150), idf(100, 100));
  EXPECT_GT(idf(1, 1000000), 0.0);
}

TEST(Bm25Test, AverageLength) {
  EXPECT_DOUBLE_EQ((CollectionStats{0, 0}).average_length(), 1.0);
  EXPECT_DOUBLE_EQ((CollectionStats{10, 0}).average_length(), 1.0);
  EXPECT_DOUBLE_EQ((CollectionStats{10, 100}).average_length(), 10.0);
  EXPECT_DOUBLE_EQ((CollectionStats{4, 10}).average_length(), 2.5);
}

TEST(Bm25Test, ParamsValidity) {
  EXPECT_TRUE((Bm25Params{}).valid());
  EXPECT_TRUE((Bm25Params{0.0, 0.0}).valid());
  EXPECT_TRUE((Bm25Params{10.0, 1.0}).valid());
  EXPECT_FALSE((Bm25Params{-0.1, 0.5}).valid());
  EXPECT_FALSE((Bm25Params{10.1, 0.5}).valid());
  EXPECT_FALSE((Bm25Params{1.2, -0.01}).valid());
  EXPECT_FALSE((Bm25Params{1.2, 1.01}).valid());
  EXPECT_FALSE((Bm25Params{std::nan(""), 0.5}).valid());
}

TEST(LengthNormTest, SmallLengthsAreExact) {
  for (uint32_t length = 0; length < 40; length++) {
    EXPECT_EQ(decode_length(encode_length(length)), length) << length;
  }
}

TEST(LengthNormTest, KnownValues) {
  // Same values as Lucene's SmallFloat byte4 encoding.
  EXPECT_EQ(encode_length(23), 23);
  EXPECT_EQ(encode_length(100), 57);
  EXPECT_EQ(decode_length(57), 96u);
  EXPECT_EQ(decode_length(255), 24u + (15u << 27));
}

TEST(LengthNormTest, EveryByteRoundTrips) {
  for (int b = 0; b < 256; b++) {
    const auto norm = static_cast<uint8_t>(b);
    EXPECT_EQ(encode_length(decode_length(norm)), norm) << b;
  }
}

TEST(LengthNormTest, DecodeIsStrictlyIncreasing) {
  for (int b = 1; b < 256; b++) {
    EXPECT_GT(decode_length(static_cast<uint8_t>(b)),
              decode_length(static_cast<uint8_t>(b - 1)))
        << b;
  }
}

// Encoding rounds down, by less than 1/8 of the decoded length, and never
// decreases as the length grows.
TEST(LengthNormTest, EncodingErrorIsBounded) {
  uint8_t previous = 0;
  for (uint64_t length = 0; length < 2000000; length += (length < 5000 ? 1 : 97)) {
    const uint8_t norm = encode_length(length);
    ASSERT_GE(norm, previous) << length;
    previous = norm;
    const uint64_t decoded = decode_length(norm);
    ASSERT_LE(decoded, length) << length;
    if (length >= 40) ASSERT_LT((length - decoded) * 8, decoded - 24) << length;
  }
}

TEST(LengthNormTest, HugeLengthsSaturate) {
  EXPECT_EQ(encode_length(std::numeric_limits<int32_t>::max()), 255);
  EXPECT_EQ(encode_length(std::numeric_limits<uint64_t>::max()), 255);
}

TEST(TermScorerTest, MatchesTheFormula) {
  const Bm25Params params{1.2, 0.75};
  const CollectionStats stats{100, 1000};  // average length 10
  const TermScorer scorer(params, stats, 5);
  for (uint32_t length : {1u, 7u, 10u, 23u}) {
    for (uint32_t tf : {1u, 3u, 20u}) {
      const double k = 1.2 * (1.0 - 0.75 + 0.75 * length / 10.0);
      const double expected = idf(100, 5) * 2.2 * tf / (tf + k);
      EXPECT_DOUBLE_EQ(scorer.score(tf, encode_length(length)), expected)
          << "length " << length << " tf " << tf;
    }
  }
}

TEST(TermScorerTest, ZeroTfScoresZero) {
  const TermScorer scorer(Bm25Params{}, CollectionStats{10, 100}, 3);
  EXPECT_EQ(scorer.score(0, 0), 0.0);
  EXPECT_EQ(scorer.score(0, 200), 0.0);
}

TEST(TermScorerTest, QueryCountMultiplies) {
  const CollectionStats stats{100, 1000};
  const TermScorer once(Bm25Params{}, stats, 5, 1);
  const TermScorer twice(Bm25Params{}, stats, 5, 2);
  EXPECT_DOUBLE_EQ(twice.score(3, 10), 2 * once.score(3, 10));
}

// The block bound score(max tf, min norm) is only valid if the score grows
// with tf and shrinks with length.
TEST(TermScorerTest, MonotonicInTfAndNorm) {
  const TermScorer scorer(Bm25Params{}, CollectionStats{1000, 50000}, 20);
  for (int norm = 0; norm < 256; norm++) {
    for (uint32_t tf = 1; tf < 100; tf++) {
      const auto n = static_cast<uint8_t>(norm);
      ASSERT_LT(scorer.score(tf, n), scorer.score(tf + 1, n));
      if (norm > 0) {
        ASSERT_LE(scorer.score(tf, n), scorer.score(tf, static_cast<uint8_t>(norm - 1)));
      }
    }
  }
}

TEST(TermScorerTest, BZeroIgnoresLength) {
  const TermScorer scorer(Bm25Params{1.2, 0.0}, CollectionStats{100, 1000}, 5);
  for (int norm = 0; norm < 256; norm++) {
    EXPECT_DOUBLE_EQ(scorer.score(4, static_cast<uint8_t>(norm)),
                     scorer.score(4, 0));
  }
}

TEST(TermScorerTest, K1ZeroIgnoresTf) {
  const TermScorer scorer(Bm25Params{0.0, 0.75}, CollectionStats{100, 1000}, 5);
  EXPECT_DOUBLE_EQ(scorer.score(1, 30), idf(100, 5));
  EXPECT_DOUBLE_EQ(scorer.score(50, 30), idf(100, 5));
}

}  // namespace
}  // namespace vts::scoring

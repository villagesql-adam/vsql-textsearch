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

// Queries: the terms of a ranked query, and Boolean queries.
//
// Boolean query syntax (follows PostgreSQL tsquery operators):
//
//   a & b        both                    a | b        either
//   !a           not                     (a | b) & c  grouping
//   a b          both (implicit &)       "a b c"      phrase
//   a <-> b      b right after a         a <3> b      b three positions after a
//   datab*       prefix (also datab:*)
//   'it''s'      a term in single quotes ('' is a quote), as to_string()
//                writes it; 'datab':* is a quoted prefix
//
// Precedence, highest first: !, the phrase operators, &, |. Every word and
// quoted phrase goes through the index's analyzer, so it is case folded,
// stemmed and filtered like the indexed text: a word that is a stopword
// disappears from the query (and its operator with it), and a word the
// analyzer splits into several terms ("e-mail") becomes a phrase. Phrase
// operators only join words and phrases.

#ifndef VTS_QUERY_QUERY_H
#define VTS_QUERY_QUERY_H

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "analysis/analyzer.h"

namespace vts::query {

// One term of a ranked (natural-language) query and how often the query
// text contains it.
struct QueryTerm {
  std::string term;
  uint32_t count;
  bool operator==(const QueryTerm &) const = default;
};

// The terms of query text for ranking, in order of first occurrence. A term
// that occurs twice counts twice in the score, as in Lucene.
std::vector<QueryTerm> ranked_terms(const analysis::Analyzer &analyzer,
                                    std::string_view text);

// A term at a position within a phrase.
struct PhraseTerm {
  std::string term;
  uint32_t offset;  // position relative to the phrase's first term
  bool prefix;
  bool operator==(const PhraseTerm &) const = default;
};

struct Node {
  enum class Kind { kTerm, kPhrase, kAnd, kOr, kNot };

  Kind kind = Kind::kTerm;
  std::string term;                 // kTerm
  bool prefix = false;              // kTerm: match terms starting with term
  std::vector<PhraseTerm> phrase;   // kPhrase: two or more, by offset
  std::vector<Node> children;       // kAnd, kOr: two or more; kNot: one

  bool operator==(const Node &) const = default;
};

// A term the score can use, from the non-negated parts of a query.
struct RankingTerm {
  std::string term;
  bool prefix;
  bool operator==(const RankingTerm &) const = default;
};

class BooleanQuery {
 public:
  // Parses text. On a syntax error returns std::nullopt and sets *error. A
  // query whose words are all stopwords parses to an empty query.
  static std::optional<BooleanQuery> parse(const analysis::Analyzer &analyzer,
                                           std::string_view text,
                                           std::string *error);

  // True if no term is left (empty text, or only stopwords); such a query
  // matches nothing.
  bool empty() const { return !root_.has_value(); }
  const Node &root() const { return *root_; }

  // Canonical text, in PostgreSQL tsquery style: 'cat' & !'dog',
  // 'out' <3> 'box', 'datab':*.
  std::string to_string() const;

  // Distinct terms of the non-negated parts, in order of first occurrence.
  std::vector<RankingTerm> ranking_terms() const;

  // True if every matching document contains at least one ranking term, so
  // a ranked scan over the ranking terms' postings finds every match (with a
  // score above zero). False for queries such as !a or a | !b.
  bool guarantees_ranking_term() const;

 private:
  explicit BooleanQuery(std::optional<Node> root) : root_(std::move(root)) {}
  std::optional<Node> root_;
};

}  // namespace vts::query

#endif  // VTS_QUERY_QUERY_H

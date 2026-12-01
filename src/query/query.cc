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

#include "query/query.h"

#include <algorithm>
#include <charconv>
#include <stdexcept>

namespace vts::query {

namespace {

using analysis::Analyzer;
using analysis::Token;

// Largest distance in a <N> operator, as in PostgreSQL.
constexpr uint32_t kMaxDistance = 16384;

class ParseError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

enum class Tok { kEnd, kAnd, kOr, kNot, kOpen, kClose, kWord, kQuoted, kDistance };

struct Lexeme {
  Tok type = Tok::kEnd;
  std::string text;       // kWord, kQuoted
  bool prefix = false;    // kWord followed by * or :*
  uint32_t distance = 0;  // kDistance
  size_t offset = 0;      // byte offset in the query, for messages
};

bool is_space(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
         c == '\v';
}

bool is_word_char(char c) {
  return !is_space(c) && c != '&' && c != '|' && c != '!' && c != '(' &&
         c != ')' && c != '"' && c != '<' && c != '*' && c != '\'';
}

class Lexer {
 public:
  explicit Lexer(std::string_view text) : text_(text) { advance(); }

  const Lexeme &peek() const { return current_; }

  Lexeme take() {
    Lexeme l = current_;
    advance();
    return l;
  }

 private:
  void advance() {
    while (pos_ < text_.size() && is_space(text_[pos_])) pos_++;
    current_ = Lexeme{};
    current_.offset = pos_;
    if (pos_ >= text_.size()) return;

    const char c = text_[pos_];
    switch (c) {
      case '&':
        current_.type = Tok::kAnd;
        pos_++;
        return;
      case '|':
        current_.type = Tok::kOr;
        pos_++;
        return;
      case '!':
        current_.type = Tok::kNot;
        pos_++;
        return;
      case '(':
        current_.type = Tok::kOpen;
        pos_++;
        return;
      case ')':
        current_.type = Tok::kClose;
        pos_++;
        return;
      case '"': {
        const size_t close = text_.find('"', pos_ + 1);
        if (close == std::string_view::npos) {
          throw ParseError("unterminated quoted phrase at offset " +
                           std::to_string(pos_));
        }
        current_.type = Tok::kQuoted;
        current_.text = std::string(text_.substr(pos_ + 1, close - pos_ - 1));
        pos_ = close + 1;
        return;
      }
      case '<':
        lex_distance();
        return;
      case '\'':
        lex_quoted_term();
        return;
      case '*':
        throw ParseError("'*' must directly follow a word, at offset " +
                         std::to_string(pos_));
      default:
        lex_word();
        return;
    }
  }

  void lex_distance() {
    if (text_.substr(pos_, 3) == "<->") {
      current_.type = Tok::kDistance;
      current_.distance = 1;
      pos_ += 3;
      return;
    }
    size_t end = pos_ + 1;
    while (end < text_.size() && text_[end] >= '0' && text_[end] <= '9') end++;
    uint32_t n = 0;
    const auto [ptr, ec] =
        std::from_chars(text_.data() + pos_ + 1, text_.data() + end, n);
    if (end == pos_ + 1 || end >= text_.size() || text_[end] != '>' ||
        ec != std::errc() || ptr != text_.data() + end || n > kMaxDistance) {
      throw ParseError("invalid phrase operator at offset " +
                       std::to_string(pos_) + " (use <-> or <N>, N up to " +
                       std::to_string(kMaxDistance) + ")");
    }
    current_.type = Tok::kDistance;
    current_.distance = n;
    pos_ = end + 1;
  }

  // A word, which may contain apostrophes ("it's") but not start with one.
  void lex_word() {
    const size_t start = pos_;
    while (pos_ < text_.size() &&
           (is_word_char(text_[pos_]) ||
            (text_[pos_] == '\'' && pos_ > start))) {
      pos_++;
    }
    std::string_view word = text_.substr(start, pos_ - start);
    current_.type = Tok::kWord;
    if (pos_ < text_.size() && text_[pos_] == '*') {
      current_.prefix = true;
      pos_++;
      if (!word.empty() && word.back() == ':') word.remove_suffix(1);
    }
    current_.text = std::string(word);
  }

  // A term in single quotes, as to_string() writes it: '' is a quote inside
  // the term, and :* or * after the closing quote makes it a prefix.
  void lex_quoted_term() {
    const size_t start = pos_;
    std::string term;
    size_t i = pos_ + 1;
    while (true) {
      if (i >= text_.size()) {
        throw ParseError("unterminated quoted term at offset " +
                         std::to_string(start));
      }
      if (text_[i] == '\'') {
        if (i + 1 < text_.size() && text_[i + 1] == '\'') {
          term += '\'';
          i += 2;
          continue;
        }
        break;
      }
      term += text_[i++];
    }
    pos_ = i + 1;
    current_.type = Tok::kWord;
    current_.text = std::move(term);
    if (text_.substr(pos_, 2) == ":*") {
      current_.prefix = true;
      pos_ += 2;
    } else if (pos_ < text_.size() && text_[pos_] == '*') {
      current_.prefix = true;
      pos_++;
    }
  }

  std::string_view text_;
  size_t pos_ = 0;
  Lexeme current_;
};

// The result of parsing part of a query: a node, or nothing when every word
// in it was dropped by the analyzer.
using Parsed = std::optional<Node>;

// An analyzed word or quoted phrase: its terms with offsets from its first
// term, and the number of positions it spans (dropped words count).
struct Piece {
  std::vector<PhraseTerm> terms;
  uint32_t width = 1;
};

Parsed node_from_terms(std::vector<PhraseTerm> terms) {
  if (terms.empty()) return std::nullopt;
  std::stable_sort(terms.begin(), terms.end(),
                   [](const PhraseTerm &a, const PhraseTerm &b) {
                     return a.offset < b.offset;
                   });
  const uint32_t base = terms.front().offset;
  for (PhraseTerm &t : terms) t.offset -= base;
  Node node;
  if (terms.size() == 1) {
    node.kind = Node::Kind::kTerm;
    node.term = std::move(terms.front().term);
    node.prefix = terms.front().prefix;
  } else {
    node.kind = Node::Kind::kPhrase;
    node.phrase = std::move(terms);
  }
  return node;
}

// Joins parts with an AND or OR, dropping empty parts and flattening nested
// nodes of the same kind.
Parsed combine(Node::Kind kind, std::vector<Parsed> parts) {
  std::vector<Node> children;
  for (Parsed &part : parts) {
    if (!part) continue;
    if (part->kind == kind) {
      for (Node &c : part->children) children.push_back(std::move(c));
    } else {
      children.push_back(std::move(*part));
    }
  }
  if (children.empty()) return std::nullopt;
  if (children.size() == 1) return std::move(children.front());
  Node node;
  node.kind = kind;
  node.children = std::move(children);
  return node;
}

class Parser {
 public:
  Parser(const Analyzer &analyzer, std::string_view text)
      : analyzer_(analyzer), lexer_(text) {}

  Parsed parse() {
    if (lexer_.peek().type == Tok::kEnd) return std::nullopt;  // empty text
    Parsed result = parse_or();
    if (lexer_.peek().type != Tok::kEnd) throw unexpected();
    return result;
  }

 private:
  static bool starts_operand(Tok t) {
    return t == Tok::kWord || t == Tok::kQuoted || t == Tok::kOpen ||
           t == Tok::kNot;
  }

  ParseError unexpected() const {
    const Lexeme &l = lexer_.peek();
    if (l.type == Tok::kEnd) return ParseError("unexpected end of query");
    return ParseError("unexpected token at offset " + std::to_string(l.offset));
  }

  Parsed parse_or() {
    std::vector<Parsed> parts;
    parts.push_back(parse_and());
    while (lexer_.peek().type == Tok::kOr) {
      lexer_.take();
      parts.push_back(parse_and());
    }
    return combine(Node::Kind::kOr, std::move(parts));
  }

  Parsed parse_and() {
    std::vector<Parsed> parts;
    parts.push_back(parse_not());
    while (true) {
      if (lexer_.peek().type == Tok::kAnd) {
        lexer_.take();
        parts.push_back(parse_not());
      } else if (starts_operand(lexer_.peek().type)) {
        parts.push_back(parse_not());  // implicit AND
      } else {
        break;
      }
    }
    return combine(Node::Kind::kAnd, std::move(parts));
  }

  Parsed parse_not() {
    if (lexer_.peek().type != Tok::kNot) return parse_phrase();
    lexer_.take();
    Parsed child = parse_not();
    if (!child) return std::nullopt;
    if (child->kind == Node::Kind::kNot) return std::move(child->children[0]);
    Node node;
    node.kind = Node::Kind::kNot;
    node.children.push_back(std::move(*child));
    return node;
  }

  Parsed parse_phrase() {
    const Tok t = lexer_.peek().type;
    if (t != Tok::kWord && t != Tok::kQuoted) {
      Parsed group = parse_group();
      if (lexer_.peek().type == Tok::kDistance) throw phrase_operand_error();
      return group;
    }

    // Each piece starts at its distance from the end of the previous one.
    std::vector<PhraseTerm> terms;
    uint32_t start = 0;
    Piece piece = analyze(lexer_.take());
    while (true) {
      for (const PhraseTerm &term : piece.terms) {
        terms.push_back(
            PhraseTerm{term.term, start + term.offset, term.prefix});
      }
      if (lexer_.peek().type != Tok::kDistance) break;
      const uint32_t distance = lexer_.take().distance;
      const Tok next = lexer_.peek().type;
      if (next != Tok::kWord && next != Tok::kQuoted) {
        throw phrase_operand_error();
      }
      start = start + piece.width - 1 + distance;
      piece = analyze(lexer_.take());
    }
    return node_from_terms(std::move(terms));
  }

  Parsed parse_group() {
    if (lexer_.peek().type != Tok::kOpen) {
      const Lexeme &l = lexer_.peek();
      if (l.type == Tok::kEnd) throw ParseError("unexpected end of query");
      throw ParseError("expected a word, a quoted phrase or '(' at offset " +
                       std::to_string(l.offset));
    }
    lexer_.take();
    Parsed inner = parse_or();
    if (lexer_.peek().type != Tok::kClose) {
      throw ParseError("missing ')' at offset " +
                       std::to_string(lexer_.peek().offset));
    }
    lexer_.take();
    return inner;
  }

  ParseError phrase_operand_error() const {
    return ParseError(
        "phrase operators only join words and quoted phrases, at offset " +
        std::to_string(lexer_.peek().offset));
  }

  Piece analyze(const Lexeme &l) {
    Piece piece;
    uint32_t first = 0;
    analyzer_.analyze(l.text, [&](const Token &token) {
      if (piece.terms.empty()) first = token.position;
      piece.terms.push_back(
          PhraseTerm{std::string(token.term), token.position - first, false});
    });
    if (piece.terms.empty()) return piece;
    piece.width = piece.terms.back().offset + 1;
    if (l.prefix) piece.terms.back().prefix = true;
    return piece;
  }

  const Analyzer &analyzer_;
  Lexer lexer_;
};

std::string quote(const std::string &term, bool prefix) {
  std::string s = "'";
  for (char c : term) {
    if (c == '\'') s += '\'';
    s += c;
  }
  s += '\'';
  if (prefix) s += ":*";
  return s;
}

// Binding strength of a node in to_string(); a child that binds less than
// its parent needs parentheses.
int precedence(const Node &node) {
  switch (node.kind) {
    case Node::Kind::kOr:
      return 1;
    case Node::Kind::kAnd:
      return 2;
    case Node::Kind::kNot:
      return 3;
    case Node::Kind::kPhrase:
    case Node::Kind::kTerm:
      return 4;
  }
  return 4;
}

std::string node_to_string(const Node &node) {
  switch (node.kind) {
    case Node::Kind::kTerm:
      return quote(node.term, node.prefix);
    case Node::Kind::kPhrase: {
      std::string s = quote(node.phrase[0].term, node.phrase[0].prefix);
      for (size_t i = 1; i < node.phrase.size(); i++) {
        const uint32_t d = node.phrase[i].offset - node.phrase[i - 1].offset;
        s += d == 1 ? " <-> " : " <" + std::to_string(d) + "> ";
        s += quote(node.phrase[i].term, node.phrase[i].prefix);
      }
      return s;
    }
    case Node::Kind::kNot: {
      const Node &child = node.children[0];
      // ! binds tighter than the phrase operators, so only a term goes
      // without parentheses.
      if (child.kind == Node::Kind::kTerm) return "!" + node_to_string(child);
      return "!(" + node_to_string(child) + ")";
    }
    case Node::Kind::kAnd:
    case Node::Kind::kOr: {
      const char *op = node.kind == Node::Kind::kAnd ? " & " : " | ";
      std::string s;
      for (size_t i = 0; i < node.children.size(); i++) {
        if (i > 0) s += op;
        const Node &child = node.children[i];
        if (precedence(child) < precedence(node)) {
          s += "(" + node_to_string(child) + ")";
        } else {
          s += node_to_string(child);
        }
      }
      return s;
    }
  }
  return {};
}

void collect_ranking_terms(const Node &node, std::vector<RankingTerm> *out) {
  const auto add = [out](const std::string &term, bool prefix) {
    const RankingTerm t{term, prefix};
    if (std::find(out->begin(), out->end(), t) == out->end()) out->push_back(t);
  };
  switch (node.kind) {
    case Node::Kind::kTerm:
      add(node.term, node.prefix);
      return;
    case Node::Kind::kPhrase:
      for (const PhraseTerm &t : node.phrase) add(t.term, t.prefix);
      return;
    case Node::Kind::kNot:
      return;  // negated terms do not rank
    case Node::Kind::kAnd:
    case Node::Kind::kOr:
      for (const Node &child : node.children) {
        collect_ranking_terms(child, out);
      }
      return;
  }
}

bool guarantees(const Node &node) {
  switch (node.kind) {
    case Node::Kind::kTerm:
    case Node::Kind::kPhrase:
      return true;
    case Node::Kind::kNot:
      return false;
    case Node::Kind::kAnd:
      return std::any_of(node.children.begin(), node.children.end(),
                         guarantees);
    case Node::Kind::kOr:
      return std::all_of(node.children.begin(), node.children.end(),
                         guarantees);
  }
  return false;
}

}  // namespace

std::vector<QueryTerm> ranked_terms(const analysis::Analyzer &analyzer,
                                    std::string_view text) {
  std::vector<QueryTerm> terms;
  analyzer.analyze(text, [&](const Token &token) {
    const auto it = std::find_if(
        terms.begin(), terms.end(),
        [&](const QueryTerm &t) { return t.term == token.term; });
    if (it != terms.end()) {
      it->count++;
    } else {
      terms.push_back(QueryTerm{std::string(token.term), 1});
    }
  });
  return terms;
}

std::optional<BooleanQuery> BooleanQuery::parse(
    const analysis::Analyzer &analyzer, std::string_view text,
    std::string *error) {
  try {
    Parser parser(analyzer, text);
    return BooleanQuery(parser.parse());
  } catch (const ParseError &e) {
    if (error != nullptr) *error = e.what();
    return std::nullopt;
  }
}

std::string BooleanQuery::to_string() const {
  return root_ ? node_to_string(*root_) : std::string();
}

std::vector<RankingTerm> BooleanQuery::ranking_terms() const {
  std::vector<RankingTerm> terms;
  if (root_) collect_ranking_terms(*root_, &terms);
  return terms;
}

bool BooleanQuery::guarantees_ranking_term() const {
  return root_ && guarantees(*root_);
}

}  // namespace vts::query

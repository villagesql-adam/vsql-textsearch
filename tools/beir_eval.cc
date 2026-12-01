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

// Indexes a BEIR dataset with the index library (no server) and writes a
// TREC run file for its test queries, to compare relevance with other BM25
// implementations (see tools/trec_eval.py).
//
//   vts_beir_eval --dataset DIR --run OUT [--analyzer lucene_english]
//                 [--k1 0.9] [--b 0.4] [--hits 1000] [--remove-query]
//                 [--memtable 500] [--fan 4] [--dump DIR]
//                 [--max-bytes N]
//
// DIR holds corpus.jsonl, queries.jsonl and qrels/test.tsv. A document is
// indexed as title + "\n" + text, as Anserini's BEIR "flat" collection does.
// The index is built in memory storage with a small memtable, so spills and
// merges run, then reopened from that storage before the queries run.
// --max-bytes keeps only documents whose title + "\n" + text is at most N
// bytes (for comparing with an index of the server's doc type, which holds
// 3000). --dump writes each document's and test query's analyzed terms to
// DIR/docs.tsv and DIR/queries.tsv (id, tab, terms separated by spaces), for
// an independent BM25 implementation to check the run against.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "analysis/analyzer.h"
#include "index/storage.h"
#include "index/text_index.h"

namespace {

using vts::index::Hit;
using vts::index::IndexOptions;
using vts::index::MemoryStorage;
using vts::index::Scan;
using vts::index::Status;
using vts::index::TextIndex;

// Every transaction committed long ago: every version is visible.
class AllCommitted final : public vts::index::TrxOracle {
 public:
  bool is_visible(vts::index::ReadView, vts::index::TrxId) const override {
    return true;
  }
  bool is_active(vts::index::TrxId) const override { return false; }
};

[[noreturn]] void die(const std::string &message) {
  std::cerr << "vts_beir_eval: " << message << "\n";
  std::exit(1);
}

void append_utf8(uint32_t cp, std::string *out) {
  if (cp < 0x80) {
    out->push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out->push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

// A JSON reader just big enough for BEIR's JSON lines: the top-level string
// members of one object; other values are skipped.
class JsonLine {
 public:
  explicit JsonLine(std::string_view s) : s_(s) {}

  bool parse(std::map<std::string, std::string> *strings) {
    ws();
    if (!eat('{')) return false;
    ws();
    if (eat('}')) return true;
    while (true) {
      std::string key;
      ws();
      if (!string(&key)) return false;
      ws();
      if (!eat(':')) return false;
      ws();
      if (peek() == '"') {
        std::string value;
        if (!string(&value)) return false;
        (*strings)[key] = std::move(value);
      } else if (!skip_value()) {
        return false;
      }
      ws();
      if (eat(',')) continue;
      return eat('}');
    }
  }

 private:
  char peek() const { return pos_ < s_.size() ? s_[pos_] : '\0'; }
  bool eat(char c) {
    if (peek() != c) return false;
    pos_++;
    return true;
  }
  void ws() {
    while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\t' ||
                                s_[pos_] == '\n' || s_[pos_] == '\r')) {
      pos_++;
    }
  }
  bool hex4(uint32_t *v) {
    if (pos_ + 4 > s_.size()) return false;
    *v = 0;
    for (int i = 0; i < 4; i++) {
      const char c = s_[pos_++];
      *v <<= 4;
      if (c >= '0' && c <= '9') {
        *v |= static_cast<uint32_t>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        *v |= static_cast<uint32_t>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        *v |= static_cast<uint32_t>(c - 'A' + 10);
      } else {
        return false;
      }
    }
    return true;
  }
  bool string(std::string *out) {
    if (!eat('"')) return false;
    while (pos_ < s_.size()) {
      const char c = s_[pos_++];
      if (c == '"') return true;
      if (c != '\\') {
        out->push_back(c);
        continue;
      }
      if (pos_ >= s_.size()) return false;
      const char e = s_[pos_++];
      switch (e) {
        case '"': out->push_back('"'); break;
        case '\\': out->push_back('\\'); break;
        case '/': out->push_back('/'); break;
        case 'b': out->push_back('\b'); break;
        case 'f': out->push_back('\f'); break;
        case 'n': out->push_back('\n'); break;
        case 'r': out->push_back('\r'); break;
        case 't': out->push_back('\t'); break;
        case 'u': {
          uint32_t cp;
          if (!hex4(&cp)) return false;
          if (cp >= 0xD800 && cp < 0xDC00 && s_.substr(pos_, 2) == "\\u") {
            pos_ += 2;
            uint32_t low;
            if (!hex4(&low) || low < 0xDC00 || low > 0xDFFF) return false;
            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
          } else if (cp >= 0xD800 && cp <= 0xDFFF) {
            cp = 0xFFFD;  // unpaired surrogate
          }
          append_utf8(cp, out);
          break;
        }
        default:
          return false;
      }
    }
    return false;
  }
  bool skip_value() {
    const char c = peek();
    if (c == '"') {
      std::string ignored;
      return string(&ignored);
    }
    if (c == '{' || c == '[') {
      int depth = 0;
      while (pos_ < s_.size()) {
        const char d = s_[pos_];
        if (d == '"') {
          std::string ignored;
          if (!string(&ignored)) return false;
          continue;
        }
        pos_++;
        if (d == '{' || d == '[') depth++;
        if (d == '}' || d == ']') {
          if (--depth == 0) return true;
        }
      }
      return false;
    }
    while (pos_ < s_.size() && s_[pos_] != ',' && s_[pos_] != '}') pos_++;
    return true;
  }

  std::string_view s_;
  size_t pos_ = 0;
};

std::vector<std::map<std::string, std::string>> read_jsonl(
    const std::string &path) {
  std::ifstream in(path);
  if (!in) die("cannot read " + path);
  std::vector<std::map<std::string, std::string>> out;
  std::string line;
  size_t n = 0;
  while (std::getline(in, line)) {
    n++;
    if (line.empty()) continue;
    std::map<std::string, std::string> fields;
    if (!JsonLine(line).parse(&fields)) {
      die(path + ":" + std::to_string(n) + ": cannot parse");
    }
    out.push_back(std::move(fields));
  }
  return out;
}

double seconds_since(std::chrono::steady_clock::time_point start) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() -
                                       start)
      .count();
}

void check(const Status &s, const char *what) {
  if (!s.is_ok()) die(std::string(what) + ": " + s.message());
}

}  // namespace

int main(int argc, char **argv) {
  std::string dataset;
  std::string run_path;
  std::string analyzer_name = "lucene_english";
  IndexOptions options;
  options.bm25.k1 = 0.9;
  options.bm25.b = 0.4;
  options.memtable_max_docs = 500;
  options.segments_per_level = 4;
  size_t hits = 1000;
  bool remove_query = false;
  std::string dump_dir;
  size_t max_bytes = 0;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    auto value = [&]() -> std::string {
      if (i + 1 >= argc) die("missing value for " + a);
      return argv[++i];
    };
    if (a == "--dataset") {
      dataset = value();
    } else if (a == "--run") {
      run_path = value();
    } else if (a == "--analyzer") {
      analyzer_name = value();
    } else if (a == "--k1") {
      options.bm25.k1 = std::stod(value());
    } else if (a == "--b") {
      options.bm25.b = std::stod(value());
    } else if (a == "--hits") {
      hits = std::stoul(value());
    } else if (a == "--memtable") {
      options.memtable_max_docs = std::stoul(value());
    } else if (a == "--fan") {
      options.segments_per_level = std::stoul(value());
    } else if (a == "--remove-query") {
      remove_query = true;
    } else if (a == "--dump") {
      dump_dir = value();
    } else if (a == "--max-bytes") {
      max_bytes = std::stoul(value());
    } else {
      die("unknown argument " + a);
    }
  }
  if (dataset.empty() || run_path.empty()) {
    die("usage: vts_beir_eval --dataset DIR --run OUT [options]");
  }

  std::string error;
  const auto analyzer = vts::analysis::Analyzer::create(analyzer_name, &error);
  if (analyzer == nullptr) die(error);

  auto corpus = read_jsonl(dataset + "/corpus.jsonl");
  const auto queries = read_jsonl(dataset + "/queries.jsonl");
  std::map<std::string, std::string> query_text;
  for (const auto &q : queries) query_text[q.at("_id")] = q.at("text");

  // Test queries in the order of the qrels file.
  std::vector<std::string> test_queries;
  {
    std::ifstream in(dataset + "/qrels/test.tsv");
    if (!in) die("cannot read qrels/test.tsv");
    std::string line;
    std::getline(in, line);  // header
    std::set<std::string> seen;
    while (std::getline(in, line)) {
      const std::string qid = line.substr(0, line.find('\t'));
      if (!qid.empty() && seen.insert(qid).second) test_queries.push_back(qid);
    }
  }

  auto terms_of = [&](std::string_view text) {
    std::string out;
    analyzer->analyze(text, [&](const vts::analysis::Token &t) {
      if (!out.empty()) out.push_back(' ');
      out.append(t.term);
    });
    return out;
  };
  auto contents_of = [](const std::map<std::string, std::string> &doc) {
    const auto title = doc.find("title");
    const auto text = doc.find("text");
    return (title == doc.end() ? std::string() : title->second) + "\n" +
           (text == doc.end() ? std::string() : text->second);
  };
  if (max_bytes > 0) {
    std::erase_if(corpus, [&](const auto &doc) {
      return contents_of(doc).size() > max_bytes;
    });
  }
  if (!dump_dir.empty()) {
    std::ofstream docs(dump_dir + "/docs.tsv");
    std::ofstream qs(dump_dir + "/queries.tsv");
    if (!docs || !qs) die("cannot write to " + dump_dir);
    for (const auto &doc : corpus) {
      docs << doc.at("_id") << "\t" << terms_of(contents_of(doc)) << "\n";
    }
    for (const std::string &qid : test_queries) {
      const auto q = query_text.find(qid);
      if (q != query_text.end()) qs << qid << "\t" << terms_of(q->second) << "\n";
    }
  }

  AllCommitted oracle;
  MemoryStorage storage;
  std::unique_ptr<TextIndex> index;
  check(TextIndex::open(analyzer.get(), options, &storage, &oracle, &index),
        "open");
  auto start = std::chrono::steady_clock::now();
  for (const auto &doc : corpus) {
    check(index->insert(contents_of(doc), doc.at("_id"), 1), "insert");
  }
  check(index->spill(), "spill");
  const double index_seconds = seconds_since(start);

  // Query the index as reopened from its storage.
  index.reset();
  check(TextIndex::open(analyzer.get(), options, &storage, &oracle, &index),
        "reopen");
  const vts::index::IndexStatus status = index->status();
  std::cerr << "documents " << status.live_versions << ", total terms "
            << status.total_length << ", segments";
  for (const auto &s : status.segments) std::cerr << " L" << s.level << ":" << s.docs;
  std::cerr << ", indexed in " << index_seconds << " s\n";

  std::ofstream run(run_path);
  if (!run) die("cannot write " + run_path);
  start = std::chrono::steady_clock::now();
  size_t missing = 0;
  for (const std::string &qid : test_queries) {
    const auto q = query_text.find(qid);
    if (q == query_text.end()) {
      missing++;
      continue;
    }
    std::unique_ptr<Scan> scan =
        index->scan(q->second, &oracle, hits + (remove_query ? 1 : 0));
    size_t rank = 0;
    while (rank < hits) {
      Hit hit;
      bool eof = true;
      check(scan->next(&hit, &eof), "scan");
      if (eof) break;
      if (remove_query && hit.pk == qid) continue;
      rank++;
      char score[32];
      std::snprintf(score, sizeof(score), "%.6f", hit.score);
      run << qid << " Q0 " << hit.pk << " " << rank << " " << score
          << " vts\n";
    }
  }
  std::cerr << test_queries.size() - missing << " queries in "
            << seconds_since(start) << " s";
  if (missing > 0) std::cerr << " (" << missing << " without text)";
  std::cerr << "\n";
  return 0;
}

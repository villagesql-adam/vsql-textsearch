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

// Random transactions against the index, played the way the server calls
// it, checked against a model of the table: every scan must return exactly
// the rows its reader sees, with the BM25 score computed from scratch.

#include <gtest/gtest.h>

#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fake_trx_oracle.h"
#include "index/text_index.h"
#include "index_test_util.h"
#include "query/text_matcher.h"

namespace vts::index {
namespace {

using test::FakeReadView;
using test::FakeTrxOracle;
using Rows = std::map<std::string, std::string>;

const std::vector<std::string> kWords = {
    "apple", "river", "stone", "cloud", "green", "night", "quick", "silver",
    "garden", "copper", "winter", "the",
    // Prefixes of two or three letters match several of these.
    "great", "grape", "rival", "stony"};

class Workload {
 public:
  explicit Workload(uint32_t seed) : rng_(seed) {
    std::string error;
    analyzer_ = analysis::Analyzer::create("english", &error);
    EXPECT_NE(analyzer_, nullptr) << error;
    // No spills, a spill every few inserts, or every few dozen.
    switch (seed % 3) {
      case 0:
        memtable_max_docs_ = 1000000;
        break;
      case 1:
        memtable_max_docs_ = 1 + rng_() % 5;
        break;
      default:
        memtable_max_docs_ = 20 + rng_() % 40;
        break;
    }
    segments_per_level_ = 2 + rng_() % 3;
    open();
  }

  void run(int steps) {
    for (int step = 0; step < steps && !::testing::Test::HasFailure();
         step++) {
      step_ = step;
      const uint32_t r = rng_() % 100;
      if (r < 8 && trx_.size() < 3) {
        begin();
      } else if (r < 50 && !trx_.empty()) {
        write(pick_trx());
      } else if (r < 56 && !trx_.empty()) {
        commit(pick_trx());
      } else if (r < 60 && !trx_.empty()) {
        rollback(pick_trx());
      } else if (r < 65 && readers_.size() < 3) {
        readers_.push_back(Reader{oracle_.read_view(), committed_});
      } else if (r < 70 && !readers_.empty()) {
        readers_.erase(readers_.begin() + rng_() % readers_.size());
      } else if (r < 85) {
        check_reader();
      } else if (r < 90) {
        check_own_view();
      } else if (r < 94) {
        check_locking();
      } else if (r < 96) {
        purge_if_quiet();
      } else if (r < 97) {
        ok(rng_() % 2 ? index_->spill() : index_->merge());
      } else if (r < 98) {
        reopen();
      } else if (r < 99) {
        crash();
      } else {
        crash_during_spill();
      }
    }
    // Finish: end everything, purge, and check the statistics.
    while (!trx_.empty()) commit(trx_.begin()->first);
    readers_.clear();
    purge_if_quiet();
    check_statistics();
  }

 private:
  struct Undo {
    bool insert;  // else a delete mark
    std::string pk;
  };

  struct Trx {
    std::map<std::string, std::optional<std::string>> writes;
    std::vector<Undo> undo;
  };

  struct Reader {
    std::unique_ptr<FakeReadView> view;
    Rows rows;
  };

  void ok(const Status &s) {
    EXPECT_TRUE(s.is_ok()) << "step " << step_ << ": " << s.message();
  }

  void open() {
    index_.reset();
    IndexOptions options;
    options.memtable_max_docs = memtable_max_docs_;
    options.segments_per_level = segments_per_level_;
    ok(TextIndex::open(analyzer_.get(), options, &storage_, &oracle_,
                       &index_));
  }

  TrxId pick_trx() {
    auto it = trx_.begin();
    std::advance(it, rng_() % trx_.size());
    return it->first;
  }

  std::string random_text() {
    std::string text;
    const size_t n = rng_() % 10;
    for (size_t i = 0; i < n; i++) {
      // Skewed, so some terms are common and some rare.
      const size_t w = std::min(rng_() % kWords.size(), rng_() % kWords.size());
      text += kWords[w] + (rng_() % 2 ? " " : ", ");
    }
    return text;
  }

  // The rows trx sees: committed rows and its own changes.
  Rows view_of(TrxId trx) const {
    Rows rows = committed_;
    for (const auto &[pk, text] : trx_.at(trx).writes) {
      if (text) {
        rows[pk] = *text;
      } else {
        rows.erase(pk);
      }
    }
    return rows;
  }

  void begin() { trx_[oracle_.begin()]; }

  void write(TrxId trx) {
    const std::string pk = "pk" + std::to_string(rng_() % 25);
    const auto lock = locks_.find(pk);
    if (lock != locks_.end() && lock->second != trx) return;  // would wait
    locks_[pk] = trx;
    Trx &t = trx_[trx];
    const Rows rows = view_of(trx);
    const bool exists = rows.contains(pk);
    if (!exists) {
      const std::string text = random_text();
      ok(index_->insert(text, pk, trx));
      t.undo.push_back(Undo{true, pk});
      t.writes[pk] = text;
    } else if (rng_() % 3 == 0) {
      ok(index_->mark_delete(pk, trx, true));
      t.undo.push_back(Undo{false, pk});
      t.writes[pk] = std::nullopt;
    } else {
      // Sometimes the same text again.
      const std::string text =
          rng_() % 4 == 0 ? rows.at(pk) : random_text();
      ok(index_->mark_delete(pk, trx, true));
      t.undo.push_back(Undo{false, pk});
      ok(index_->insert(text, pk, trx));
      t.undo.push_back(Undo{true, pk});
      t.writes[pk] = text;
    }
  }

  void release_locks(TrxId trx) {
    std::erase_if(locks_, [trx](const auto &l) { return l.second == trx; });
  }

  void commit(TrxId trx) {
    Trx &t = trx_.at(trx);
    committed_ = view_of(trx);
    for (const Undo &u : t.undo) {
      if (!u.insert) purge_queue_.emplace_back(u.pk, trx);
    }
    oracle_.end(trx);
    release_locks(trx);
    trx_.erase(trx);
  }

  void undo_all(TextIndex &index, TrxId trx) {
    const Trx &t = trx_.at(trx);
    for (auto u = t.undo.rbegin(); u != t.undo.rend(); ++u) {
      if (u->insert) {
        ok(index.purge(u->pk, trx));
      } else {
        ok(index.mark_delete(u->pk, trx, false));
      }
    }
  }

  void rollback(TrxId trx) {
    undo_all(*index_, trx);
    oracle_.end(trx);
    release_locks(trx);
    trx_.erase(trx);
  }

  std::string random_query() {
    std::string q = kWords[rng_() % kWords.size()];
    if (rng_() % 2) q += " " + kWords[rng_() % kWords.size()];
    return q;
  }

  // A filter of phrases, word distances and prefixes over two or three
  // words, some of them combined with the Boolean operators.
  std::string random_filter() {
    auto word = [&] { return kWords[rng_() % kWords.size()]; };
    auto prefix = [&] { return word().substr(0, 2 + rng_() % 2) + "*"; };
    switch (rng_() % 6) {
      case 0:
        return "\"" + word() + " " + word() + "\"";
      case 1:
        return "\"" + word() + " " + word() + " " + word() + "\"";
      case 2:
        return word() + " <" + std::to_string(1 + rng_() % 3) + "> " + word();
      case 3:
        return word() + " <-> " + prefix();
      case 4:
        return word() + " & !\"" + word() + " " + word() + "\"";
      default:
        return "\"" + word() + " " + word() + "\" | " + prefix();
    }
  }

  void check(ReadView view, const Rows &rows, const char *what) {
    const std::string q = random_query();
    const size_t batch = 1 + rng_() % 12;
    // Half the scans have a filter, decided from postings and positions.
    std::string filter;
    std::optional<query::TextMatcher> matcher;
    if (rng_() % 2) {
      filter = random_filter();
      std::string error;
      matcher = query::TextMatcher::parse(analyzer_, filter, &error);
      ASSERT_TRUE(matcher.has_value()) << filter << ": " << error;
    }
    std::unique_ptr<Scan> scan =
        index_->scan(q, view, batch, matcher ? &matcher->query() : nullptr);
    const std::vector<Hit> hits = test::all_hits(*scan);
    test::expect_ranked(hits);
    for (const Hit &h : hits) {
      const auto row = rows.find(h.pk);
      ASSERT_NE(row, rows.end()) << what << " at step " << step_;
    }
    std::vector<test::PkScore> expected =
        test::expected_hits(*analyzer_, *scan, rows);
    if (matcher) {
      std::erase_if(expected, [&](const test::PkScore &e) {
        return !matcher->matches(rows.at(e.pk));
      });
    }
    ASSERT_EQ(test::canonical(test::pk_scores(hits)), expected)
        << what << " at step " << step_ << ", query '" << q << "', filter '"
        << filter << "', batch " << batch;
  }

  void check_reader() {
    if (readers_.empty()) {
      check(oracle_.read_view().get(), committed_, "new reader");
      return;
    }
    const Reader &r = readers_[rng_() % readers_.size()];
    check(r.view.get(), r.rows, "old reader");
  }

  void check_own_view() {
    if (trx_.empty()) return;
    const TrxId trx = pick_trx();
    check(oracle_.read_view(trx).get(), view_of(trx), "own view");
  }

  // A locking read as the server does it: lock each hit's row, which waits
  // for the transaction changing it to end, then validate. Here the row's
  // locker, if any, is assumed to commit, so only rows without a pending
  // change are checked: they must be returned exactly once.
  void check_locking() {
    const std::string q = random_query();
    std::unique_ptr<Scan> scan = index_->scan(q, nullptr, 1 + rng_() % 12);
    const std::vector<Hit> hits = test::all_hits(*scan);
    std::map<std::string, int> valid;
    for (const Hit &h : hits) {
      if (locks_.contains(h.pk)) continue;
      if (index_->validate(h, h.ins_trx)) valid[h.pk]++;
    }
    for (const auto &[pk, text] : committed_) {
      if (locks_.contains(pk)) continue;
      const bool matches = test::reference_score(*analyzer_, *scan, text)
                               .has_value();
      EXPECT_EQ(valid[pk], matches ? 1 : 0)
          << "locking read at step " << step_ << ", query '" << q << "', "
          << pk;
    }
    for (const auto &[pk, n] : valid) {
      EXPECT_TRUE(committed_.contains(pk))
          << "locking read at step " << step_ << " validated deleted row "
          << pk;
    }
  }

  // Purge runs once no reader can see what it removes.
  void purge_if_quiet() {
    if (!readers_.empty()) return;
    for (const auto &[pk, trx] : purge_queue_) ok(index_->purge(pk, trx));
    purge_queue_.clear();
  }

  // Reload from the durable state, as after the index was evicted from the
  // cache. Active transactions carry on.
  void reopen() {
    readers_.clear();
    open();
  }

  // A crash: reopen, then recovery rolls back every active transaction.
  void crash() {
    readers_.clear();
    open();
    while (!trx_.empty()) rollback(trx_.begin()->first);
  }

  // A crash at some step of a spill or merge: the state storage has then
  // is what a restart finds.
  void crash_during_spill() {
    storage_.crash_after(rng_() % 12);
    (void)(rng_() % 2 ? index_->spill() : index_->merge());
    const MemoryStorage durable = storage_;
    index_.reset();
    storage_ = durable;
    crash();
    // No blob is left behind: the log and the segments only.
    EXPECT_EQ(storage_.blob_count(), 1 + index_->segment_count())
        << "step " << step_;
  }

  void check_statistics() {
    uint64_t total = 0;
    std::map<std::string, uint64_t> df;
    for (const auto &[pk, text] : committed_) {
      std::set<std::string> distinct;
      analyzer_->analyze(text, [&](const analysis::Token &t) {
        distinct.insert(std::string(t.term));
        total++;
      });
      for (const std::string &term : distinct) df[term]++;
    }
    EXPECT_EQ(index_->live_versions(), committed_.size());
    EXPECT_EQ(index_->stats().doc_count, committed_.size());
    EXPECT_EQ(index_->stats().total_length, total);
    // Segments keep counting versions that died after they were written.
    for (const auto &[term, n] : df) {
      if (index_->segment_count() == 0) {
        EXPECT_EQ(index_->doc_freq(term), n) << term;
      } else {
        EXPECT_GE(index_->doc_freq(term), n) << term;
      }
    }
    // A reopened index agrees.
    reopen();
    EXPECT_EQ(index_->live_versions(), committed_.size());
    EXPECT_EQ(index_->stats().total_length, total);
    EXPECT_EQ(storage_.blob_count(), 1 + index_->segment_count());
    check(oracle_.read_view().get(), committed_, "final reader");
  }

  std::mt19937 rng_;
  int step_ = 0;
  std::shared_ptr<const analysis::Analyzer> analyzer_;
  FakeTrxOracle oracle_;
  size_t memtable_max_docs_ = 0;
  size_t segments_per_level_ = 0;
  MemoryStorage storage_;
  std::unique_ptr<TextIndex> index_;

  Rows committed_;
  std::map<TrxId, Trx> trx_;
  std::map<std::string, TrxId> locks_;
  std::vector<std::pair<std::string, TrxId>> purge_queue_;
  std::vector<Reader> readers_;
};

TEST(TextIndexRandomTest, MatchesTheTableModel) {
  for (uint32_t seed = 1; seed <= 40; seed++) {
    SCOPED_TRACE("seed " + std::to_string(seed));
    Workload w(seed);
    w.run(1500);
    if (::testing::Test::HasFailure()) return;
  }
}

}  // namespace
}  // namespace vts::index

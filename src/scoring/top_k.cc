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

#include "scoring/top_k.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vts::scoring {

namespace {

// Score bounds are sums of doubles added in a different order than the
// scores they bound, so a bound can round slightly below the true score.
// Pruning only when a bound is below the threshold by more than this margin
// keeps the result exact.
constexpr double kRelativeSlack = 1e-9;

bool may_beat(double bound, double threshold) {
  return bound + kRelativeSlack * std::max(1.0, std::fabs(bound)) > threshold;
}

// A function object rather than a function, so the heap and sort routines
// inline it.
struct RanksBefore {
  bool operator()(const ScoredDoc &a, const ScoredDoc &b) const {
    return a.score > b.score || (a.score == b.score && a.doc < b.doc);
  }
};
constexpr RanksBefore ranks_before;

// The k best documents seen so far; the worst of them is at the front.
class TopK {
 public:
  explicit TopK(size_t k) : k_(k) { heap_.reserve(k); }

  // Score a new document must beat to enter: documents arrive in ascending
  // order, so one that only ties the current worst ranks after it.
  double threshold() const {
    return heap_.size() < k_ ? -std::numeric_limits<double>::infinity()
                             : heap_.front().score;
  }

  // Whether offer() would keep doc with this score. The location does not
  // affect the ranking, so it is fetched only when this is true.
  bool would_enter(DocId doc, double score) const {
    return heap_.size() < k_ ||
           ranks_before(ScoredDoc{doc, score}, heap_.front());
  }

  void offer(const ScoredDoc &d) {
    if (heap_.size() < k_) {
      heap_.push_back(d);
      std::push_heap(heap_.begin(), heap_.end(), ranks_before);
    } else if (ranks_before(d, heap_.front())) {
      std::pop_heap(heap_.begin(), heap_.end(), ranks_before);
      heap_.back() = d;
      std::push_heap(heap_.begin(), heap_.end(), ranks_before);
    }
  }

  std::vector<ScoredDoc> take() {
    std::sort(heap_.begin(), heap_.end(), ranks_before);
    return std::move(heap_);
  }

 private:
  size_t k_;
  std::vector<ScoredDoc> heap_;
};

// Adds up the contributions of the terms positioned on one document, always
// in the order the terms were given, so both algorithms produce bit-identical
// scores.
class ScoreSum {
 public:
  explicit ScoreSum(size_t terms) : contributions_(terms, 0.0) {}

  void add(size_t term, double score) { contributions_[term] = score; }

  double take() {
    double sum = 0.0;
    for (double &c : contributions_) {
      sum += c;
      c = 0.0;
    }
    return sum;
  }

 private:
  std::vector<double> contributions_;
};

struct Cursor {
  PostingCursor *postings;
  const TermScorer *scorer;
  double bound;  // highest score this term gives any document
  size_t index;  // position in the caller's term list
  DocId doc;     // postings->doc(), refreshed after each move
};

// A cursor's last block_info answer: the block holding the first document
// >= from, which ends at last and gives at most score. Any target in [from,
// last] has the same answer. Kept apart from Cursor, which is copied each
// time the order changes.
struct CachedBlock {
  DocId from = kNoMoreDocs;
  DocId last = 0;
  double score = 0.0;
};

// Adds the bound of c's block for target to *bound and lowers *next_doc to
// the document after that block. Adds nothing if c has no document >= target.
void add_block_bound(const Cursor &c, CachedBlock &cached, DocId target,
                     double *bound, DocId *next_doc, TopKStats &s) {
  if (target < cached.from || target > cached.last) {
    s.block_lookups++;
    PostingCursor::BlockInfo block;
    if (!c.postings->block_info(target, &block)) return;
    cached.from = target;
    cached.last = block.last_doc;
    cached.score = c.scorer->score(block.max_tf, block.min_norm);
  }
  s.block_bounds++;
  *bound += cached.score;
  *next_doc = std::min(*next_doc, cached.last + 1);
}

bool cursor_before(const Cursor &a, const Cursor &b) {
  return a.doc < b.doc || (a.doc == b.doc && a.index < b.index);
}

// Moves cursors[i], whose document has only grown, to its place among the
// cursors after it, which are in order.
void sink(std::vector<Cursor> &cursors, size_t i) {
  Cursor moved = cursors[i];
  moved.doc = moved.postings->doc();
  // Shift the cursors it passes one place back, then write it once.
  while (i + 1 < cursors.size() && cursor_before(cursors[i + 1], moved)) {
    cursors[i] = cursors[i + 1];
    i++;
  }
  cursors[i] = moved;
}

// Restores the order after cursors[first..last] have moved, and drops the
// exhausted ones, which sort last.
void restore_order(std::vector<Cursor> &cursors, size_t first, size_t last) {
  for (size_t i = last + 1; i-- > first;) sink(cursors, i);
  while (!cursors.empty() && cursors.back().doc == kNoMoreDocs) {
    cursors.pop_back();
  }
}

}  // namespace

std::vector<ScoredDoc> top_k_block_max_wand(
    const std::vector<ScoringTerm> &terms, size_t k, const DocFilter &accept,
    TopKStats *stats) {
  if (k == 0) return {};
  TopKStats local;
  TopKStats &s = stats != nullptr ? *stats : local;

  std::vector<Cursor> cursors;
  for (size_t i = 0; i < terms.size(); i++) {
    PostingCursor *p = terms[i].cursor;
    if (p->doc() == kNoMoreDocs) continue;
    cursors.push_back(Cursor{
        p, terms[i].scorer, terms[i].scorer->score(p->max_tf(), p->min_norm()),
        i, p->doc()});
  }
  std::sort(cursors.begin(), cursors.end(), cursor_before);

  std::vector<CachedBlock> blocks(terms.size());
  TopK top(k);
  ScoreSum sum(terms.size());
  // cursors is in document order, holds no exhausted cursor, and is put
  // back in order after every move.
  while (!cursors.empty()) {
    // Pivot: the first document whose terms' whole-list bounds together
    // could beat the threshold. Every document before it contains only
    // terms from cursors[0..pivot), whose bounds cannot.
    const double threshold = top.threshold();
    double bound = 0.0;
    size_t pivot = cursors.size();
    for (size_t i = 0; i < cursors.size(); i++) {
      bound += cursors[i].bound;
      if (may_beat(bound, threshold)) {
        pivot = i;
        break;
      }
    }
    if (pivot == cursors.size()) break;
    const DocId pivot_doc = cursors[pivot].doc;
    while (pivot + 1 < cursors.size() && cursors[pivot + 1].doc == pivot_doc) {
      pivot++;
    }

    // Block bound: the blocks of cursors[0..pivot] that hold pivot_doc or
    // the documents after it. Until the first of those blocks ends, no
    // document can score more than the sum of their maximums.
    double block_bound = 0.0;
    DocId next_doc =
        pivot + 1 < cursors.size() ? cursors[pivot + 1].doc : kNoMoreDocs;
    for (size_t i = 0; i <= pivot; i++) {
      add_block_bound(cursors[i], blocks[cursors[i].index], pivot_doc,
                      &block_bound, &next_doc, s);
    }

    if (may_beat(block_bound, threshold)) {
      if (cursors[0].doc == pivot_doc) {
        // Every cursor up to the pivot is on pivot_doc: score it, and ask
        // the filter only if the score would enter the top k.
        for (size_t i = 0; i <= pivot; i++) {
          const PostingCursor &p = *cursors[i].postings;
          sum.add(cursors[i].index, cursors[i].scorer->score(p.tf(), p.norm()));
        }
        s.docs_scored++;
        const double score = sum.take();
        if (top.would_enter(pivot_doc, score)) {
          const DocLocation location = cursors[0].postings->location();
          if (accept) s.filter_calls++;
          if (!accept || accept(pivot_doc, location)) {
            s.docs_offered++;
            top.offer(ScoredDoc{pivot_doc, score, location});
          }
        }
        for (size_t i = 0; i <= pivot; i++) cursors[i].postings->next();
        restore_order(cursors, 0, pivot);
      } else {
        // Bring a cursor that is behind up to the pivot: the one with the
        // highest bound, which skips the most.
        size_t best = 0;
        for (size_t i = 1; i < pivot; i++) {
          if (cursors[i].doc < pivot_doc &&
              cursors[i].bound > cursors[best].bound) {
            best = i;
          }
        }
        cursors[best].postings->advance(pivot_doc);
        restore_order(cursors, best, best);
      }
    } else {
      // Nothing before next_doc can beat the threshold.
      s.blocks_skipped++;
      if (next_doc <= pivot_doc) next_doc = pivot_doc + 1;
      size_t best = 0;
      for (size_t i = 1; i <= pivot; i++) {
        if (cursors[i].bound > cursors[best].bound) best = i;
      }
      cursors[best].postings->advance(next_doc);
      restore_order(cursors, best, best);
    }
  }
  return top.take();
}

std::vector<ScoredDoc> top_k_exhaustive(const std::vector<ScoringTerm> &terms,
                                        size_t k, const DocFilter &accept,
                                        TopKStats *stats) {
  if (k == 0) return {};
  TopKStats local;
  TopKStats &s = stats != nullptr ? *stats : local;

  TopK top(k);
  ScoreSum sum(terms.size());
  while (true) {
    DocId doc = kNoMoreDocs;
    for (const ScoringTerm &t : terms) doc = std::min(doc, t.cursor->doc());
    if (doc == kNoMoreDocs) break;
    DocLocation location;
    for (const ScoringTerm &t : terms) {
      if (t.cursor->doc() == doc) {
        location = t.cursor->location();
        break;
      }
    }
    const bool accepted = !accept || accept(doc, location);
    for (size_t i = 0; i < terms.size(); i++) {
      PostingCursor &p = *terms[i].cursor;
      if (p.doc() != doc) continue;
      if (accepted) sum.add(i, terms[i].scorer->score(p.tf(), p.norm()));
      p.next();
    }
    if (accepted) {
      s.docs_scored++;
      top.offer(ScoredDoc{doc, sum.take(), location});
    }
  }
  return top.take();
}

}  // namespace vts::scoring

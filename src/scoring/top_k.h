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

// Top-k retrieval: the k highest-scoring documents that contain at least one
// query term. Results are ordered by score descending, then by document
// ascending, so equal scores always resolve the same way.

#ifndef VTS_SCORING_TOP_K_H
#define VTS_SCORING_TOP_K_H

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "scoring/bm25.h"
#include "scoring/posting_cursor.h"

namespace vts::scoring {

struct ScoredDoc {
  DocId doc;
  double score;
  // Where doc was stored when it was scored; not part of its identity.
  DocLocation location{};
  bool operator==(const ScoredDoc &o) const {
    return doc == o.doc && score == o.score;
  }
};

// One query term: its postings and its scorer. The cursor is consumed.
struct ScoringTerm {
  PostingCursor *cursor;
  const TermScorer *scorer;
};

// Decides whether a document may be returned (live, visible to the reader).
// Block-Max WAND asks only about a scored document that would enter the
// current top k; top_k_exhaustive asks about every document before scoring
// it. location is where a cursor positioned on the document found it.
using DocFilter = std::function<bool(DocId, DocLocation location)>;

struct TopKStats {
  uint64_t docs_scored = 0;    // documents fully scored
  uint64_t blocks_skipped = 0;  // times a block-max bound skipped ahead
  uint64_t block_bounds = 0;    // block bounds used, one per cursor and pivot
  uint64_t block_lookups = 0;   // of those, the ones that looked up the block
  uint64_t filter_calls = 0;    // documents whose score would enter, so the
                                // filter was asked about them
  uint64_t docs_offered = 0;    // documents put into the top k
};

// Exact top-k by Block-Max WAND (Ding and Suel, 2011): documents and whole
// blocks whose score bound cannot beat the current k-th best are skipped
// without being scored. Returns the same results as top_k_exhaustive.
std::vector<ScoredDoc> top_k_block_max_wand(
    const std::vector<ScoringTerm> &terms, size_t k,
    const DocFilter &accept = {}, TopKStats *stats = nullptr);

// Scores every document that contains a query term. The reference that
// Block-Max WAND is tested against.
std::vector<ScoredDoc> top_k_exhaustive(const std::vector<ScoringTerm> &terms,
                                        size_t k, const DocFilter &accept = {},
                                        TopKStats *stats = nullptr);

}  // namespace vts::scoring

#endif  // VTS_SCORING_TOP_K_H

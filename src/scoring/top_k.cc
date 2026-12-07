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

#include "scoring/wand.h"

namespace vts::scoring {

std::vector<ScoredDoc> top_k_block_max_wand(
    const std::vector<ScoringTerm> &terms, size_t k, const DocFilter &accept,
    TopKStats *stats) {
  if (k == 0) return {};
  TopKStats local;
  wand::Search search(k, terms.size(), accept,
                      stats != nullptr ? *stats : local);
  std::vector<wand::Term<PostingCursor>> part;
  part.reserve(terms.size());
  for (size_t i = 0; i < terms.size(); i++) {
    part.push_back(
        wand::Term<PostingCursor>{terms[i].cursor, terms[i].scorer, i});
  }
  wand::search_part(part, search);
  return search.top.take();
}

std::vector<ScoredDoc> top_k_exhaustive(const std::vector<ScoringTerm> &terms,
                                        size_t k, const DocFilter &accept,
                                        TopKStats *stats) {
  if (k == 0) return {};
  TopKStats local;
  TopKStats &s = stats != nullptr ? *stats : local;

  wand::TopK top(k);
  wand::ScoreSum sum(terms.size());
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

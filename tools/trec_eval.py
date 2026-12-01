#!/usr/bin/env python3
# Copyright (c) 2026 VillageSQL Contributors
#
# This program is free software; you can redistribute it and/or
# modify it under the terms of the GNU General Public License
# as published by the Free Software Foundation; either version 2
# of the License, or (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, see <https://www.gnu.org/licenses/>.

"""nDCG@10, R@100 and R@1000 of a TREC run, computed as trec_eval -c does.

    trec_eval.py QRELS RUN

QRELS is a BEIR qrels TSV (query-id, corpus-id, score, with a header).
Like trec_eval, each query's results are ordered by score descending, then
by document id descending (the rank column is ignored); gains are the
relevance levels; -c averages over every query in the qrels, a query with
no results counting 0.
"""

import math
import sys
from collections import defaultdict


def read_qrels(path):
    qrels = defaultdict(dict)
    with open(path) as f:
        next(f)  # header
        for line in f:
            qid, did, rel = line.rstrip("\n").split("\t")
            qrels[qid][did] = int(rel)
    return qrels


def read_run(path):
    run = defaultdict(list)
    with open(path) as f:
        for line in f:
            qid, _, did, _, score, _ = line.split()
            run[qid].append((float(score), did))
    for qid in run:
        run[qid].sort(key=lambda r: (r[0], r[1]), reverse=True)
    return run


def ndcg_cut(ranked, rels, k):
    dcg = 0.0
    for i, (_, did) in enumerate(ranked[:k]):
        gain = rels.get(did, 0)
        if gain > 0:
            dcg += gain / math.log2(i + 2)
    ideal = sorted((r for r in rels.values() if r > 0), reverse=True)[:k]
    idcg = sum(g / math.log2(i + 2) for i, g in enumerate(ideal))
    return dcg / idcg if idcg > 0 else 0.0


def recall(ranked, rels, k):
    relevant = {d for d, r in rels.items() if r > 0}
    if not relevant:
        return 0.0
    found = sum(1 for _, did in ranked[:k] if did in relevant)
    return found / len(relevant)


def main():
    qrels = read_qrels(sys.argv[1])
    run = read_run(sys.argv[2])
    queries = [q for q in qrels if any(r > 0 for r in qrels[q].values())]
    metrics = {
        "nDCG@10": lambda r, q: ndcg_cut(r, q, 10),
        "R@100": lambda r, q: recall(r, q, 100),
        "R@1000": lambda r, q: recall(r, q, 1000),
    }
    for name, fn in metrics.items():
        total = sum(fn(run.get(q, []), qrels[q]) for q in queries)
        print(f"{name}\t{total / len(queries):.4f}")


if __name__ == "__main__":
    main()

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

"""A BM25 ranking written from the formula, to check vts_beir_eval's runs.

    bm25_reference.py DUMP_DIR RUN [--k1 0.9] [--b 0.4] [--hits 1000]
                      [--remove-query]

DUMP_DIR is what vts_beir_eval --dump wrote (the analyzed terms of every
document and test query). Ranks every document by Lucene-style BM25 (one
byte length norms as Lucene's SmallFloat.intToByte4, written here from
Lucene's description, not from the C++ code) and compares the top hits and
their scores with RUN. Exits 1 on the first difference.
"""

import math
import sys
from collections import Counter, defaultdict

NUM_FREE_VALUES = 24  # 255 - longToInt4(Integer.MAX_VALUE)


def long_to_int4(i):
    num_bits = i.bit_length()
    if num_bits < 4:
        return i
    shift = num_bits - 4
    encoded = (i >> shift) & 0x07
    return encoded | ((shift + 1) << 3)


def int4_to_long(i):
    bits = i & 0x07
    shift = (i >> 3) - 1
    return bits if shift == -1 else (bits | 0x08) << shift


def int_to_byte4(i):
    if i < NUM_FREE_VALUES:
        return i
    return NUM_FREE_VALUES + long_to_int4(i - NUM_FREE_VALUES)


def byte4_to_int(b):
    if b < NUM_FREE_VALUES:
        return b
    return NUM_FREE_VALUES + int4_to_long(b - NUM_FREE_VALUES)


def read_tsv(path):
    rows = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            key, _, terms = line.rstrip("\n").partition("\t")
            rows.append((key, terms.split(" ") if terms else []))
    return rows


def main():
    args = sys.argv[1:]
    k1, b, hits, remove_query = 0.9, 0.4, 1000, False
    rest = []
    i = 0
    while i < len(args):
        if args[i] == "--k1":
            k1 = float(args[i + 1]); i += 2
        elif args[i] == "--b":
            b = float(args[i + 1]); i += 2
        elif args[i] == "--hits":
            hits = int(args[i + 1]); i += 2
        elif args[i] == "--remove-query":
            remove_query = True; i += 1
        else:
            rest.append(args[i]); i += 1
    dump_dir, run_path = rest

    docs = read_tsv(f"{dump_dir}/docs.tsv")
    queries = read_tsv(f"{dump_dir}/queries.tsv")
    n = len(docs)
    total = sum(len(t) for _, t in docs)
    avgdl = total / n
    postings = defaultdict(list)  # term -> [(doc index, tf)]
    norms = []
    for d, (_, terms) in enumerate(docs):
        norms.append(int_to_byte4(len(terms)))
        for term, tf in Counter(terms).items():
            postings[term].append((d, tf))
    length_factor = [k1 * (1 - b + b * byte4_to_int(x) / avgdl)
                     for x in range(256)]

    def idf(df):
        df = min(df, n)
        return math.log(1 + (n - df + 0.5) / (df + 0.5))

    expected = {}
    for qid, terms in queries:
        counts = Counter(terms)
        order = list(dict.fromkeys(terms))  # first occurrence order
        contributions = defaultdict(lambda: [0.0] * len(order))
        for j, term in enumerate(order):
            plist = postings.get(term, [])
            weight = counts[term] * idf(len(plist)) * (k1 + 1)
            for d, tf in plist:
                contributions[d][j] = weight * tf / (tf + length_factor[norms[d]])
        scored = []
        for d, parts in contributions.items():
            s = 0.0
            for p in parts:
                s += p
            scored.append((-s, d))
        scored.sort()
        ranked = []
        for neg, d in scored:
            if remove_query and docs[d][0] == qid:
                continue
            ranked.append((docs[d][0], f"{-neg:.6f}"))
            if len(ranked) == hits:
                break
        expected[qid] = ranked

    actual = defaultdict(list)
    with open(run_path) as f:
        for line in f:
            qid, _, did, _, score, _ = line.split()
            actual[qid].append((did, score))

    print(f"documents {n}, total terms {total}")
    compared = 0
    for qid, ranked in expected.items():
        got = actual.get(qid, [])
        if got != ranked:
            for r, (e, a) in enumerate(zip(ranked, got)):
                if e != a:
                    print(f"query {qid} rank {r + 1}: reference {e}, run {a}")
                    break
            else:
                print(f"query {qid}: reference {len(ranked)} hits, "
                      f"run {len(got)}")
            sys.exit(1)
        compared += len(ranked)
    print(f"{len(expected)} queries, {compared} hits: identical")


if __name__ == "__main__":
    main()

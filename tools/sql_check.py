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

"""Checks the server end to end against vts_beir_eval.

    sql_check.py --dataset DIR --run RUN --mysql MYSQL --socket SOCK
                 [--max-bytes 3000] [--memtable 500] [--fan 4]
                 [--hits 1000] [--analyzer lucene_english]

Loads the BEIR documents whose title + "\\n" + text fits in max-bytes into a
table with a bm25 index (in corpus order, so document ids match), runs every
test query as ORDER BY bm25_distance(...) LIMIT hits with the score in the
select list, and compares ids, order and scores with RUN, which vts_beir_eval
wrote for the same subset and settings (without --remove-query). Exits 1 on
the first difference.
"""

import argparse
import json
import subprocess
import sys


def sql_string(s):
    return "'" + s.replace("\\", "\\\\").replace("'", "\\'") + "'"


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--dataset", required=True)
    p.add_argument("--run", required=True)
    p.add_argument("--mysql", required=True)
    p.add_argument("--socket", required=True)
    p.add_argument("--max-bytes", type=int, default=3000)
    p.add_argument("--memtable", type=int, default=500)
    p.add_argument("--fan", type=int, default=4)
    p.add_argument("--hits", type=int, default=1000)
    p.add_argument("--analyzer", default="lucene_english")
    a = p.parse_args()

    docs = []
    with open(f"{a.dataset}/corpus.jsonl", encoding="utf-8") as f:
        for line in f:
            d = json.loads(line)
            contents = d.get("title", "") + "\n" + d.get("text", "")
            if len(contents.encode("utf-8")) <= a.max_bytes:
                docs.append((d["_id"], contents))
    queries = {}
    with open(f"{a.dataset}/queries.jsonl", encoding="utf-8") as f:
        for line in f:
            d = json.loads(line)
            queries[d["_id"]] = d["text"]
    test = []
    with open(f"{a.dataset}/qrels/test.tsv") as f:
        next(f)
        for line in f:
            qid = line.split("\t")[0]
            if qid not in test:
                test.append(qid)

    def mysql(sql):
        r = subprocess.run(
            [a.mysql, "-uroot", "-S", a.socket, "--batch", "--skip-column-names",
             "--default-character-set=utf8mb4"],
            input=sql, capture_output=True, text=True, encoding="utf-8")
        if r.returncode != 0:
            sys.exit(f"mysql failed: {r.stderr.strip()[:500]}")
        return r.stdout

    # The extension may be installed already.
    subprocess.run(
        [a.mysql, "-uroot", "-S", a.socket, "-e",
         "SET PERSIST vsql_allow_preview_extensions = ON; "
         "INSTALL EXTENSION vsql_textsearch;"],
        capture_output=True)
    load = [
        "DROP DATABASE IF EXISTS vts_check;",
        "CREATE DATABASE vts_check;",
        "USE vts_check;",
        "CREATE TABLE corpus (id VARCHAR(64) PRIMARY KEY, "
        f"body DOC({a.max_bytes}));",
        "CREATE INDEX idx_body ON corpus (body) "
        "USING EXTENDED(vsql_textsearch.bm25) "
        f"WITH (analyzer = {sql_string(a.analyzer)}, k1 = 0.9, b = 0.4, "
        f"memtable_docs = {a.memtable}, segments_per_level = {a.fan});",
    ]
    for i in range(0, len(docs), 50):
        rows = ", ".join(f"({sql_string(d)}, {sql_string(c)})"
                         for d, c in docs[i:i + 50])
        load.append(f"INSERT INTO corpus VALUES {rows};")
    load.append("SELECT COUNT(*) FROM corpus;")
    count = mysql("\n".join(load)).strip()
    print(f"loaded {count} of {len(docs)} documents")

    stmts = ["USE vts_check;"]
    for qid in test:
        q = sql_string(queries[qid])
        stmts.append(f"SELECT 'Q', {sql_string(qid)};")
        stmts.append(f"SELECT id, bm25_distance(body, {q}) FROM corpus "
                     f"ORDER BY bm25_distance(body, {q}) LIMIT {a.hits};")
    actual = {}
    current = None
    for line in mysql("\n".join(stmts)).splitlines():
        left, _, right = line.partition("\t")
        if left == "Q":
            current = right
            actual[current] = []
        else:
            actual[current].append((left, f"{-float(right):.6f}"))

    expected = {}
    with open(a.run) as f:
        for line in f:
            qid, _, did, _, score, _ = line.split()
            expected.setdefault(qid, []).append((did, score))

    hits = 0
    for qid in test:
        want = expected.get(qid, [])
        got = actual.get(qid, [])
        if want != got:
            for r, (w, g) in enumerate(zip(want, got)):
                if w != g:
                    sys.exit(f"query {qid} rank {r + 1}: harness {w}, sql {g}")
            sys.exit(f"query {qid}: harness {len(want)} hits, sql {len(got)}")
        hits += len(want)
    print(f"{len(test)} queries, {hits} hits: identical")


if __name__ == "__main__":
    main()

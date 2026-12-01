# Compares the scores of an index scan for 'fox' on $table with the BM25
# formula for k1 = $k1 and b = $b, over the corpus and the expected table of
# bm25_params.test (N = 4, df = 3, average length 11 / 4). The constants are
# doubles: DECIMAL division would keep only 4 more digits.

eval SELECT r.id, ROUND(r.score, 6) AS score,
  ROUND(LN(1 + 1.5e0 / 3.5e0) * e.tf * ($k1 + 1) /
        (e.tf + $k1 * (1 - $b + $b * e.len / 2.75e0)), 6) AS formula,
  ROUND(r.score, 6) =
  ROUND(LN(1 + 1.5e0 / 3.5e0) * e.tf * ($k1 + 1) /
        (e.tf + $k1 * (1 - $b + $b * e.len / 2.75e0)), 6) AS same
FROM (SELECT id, -bm25_distance(body, 'fox') AS score FROM $table
      ORDER BY bm25_distance(body, 'fox') LIMIT 10) AS r
JOIN expected AS e USING (id)
ORDER BY r.id;

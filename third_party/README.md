# Third-party code and data

## snowball/

Snowball stemmers, BSD-3-Clause (see `snowball/COPYING`).

- `runtime/`: `api.c`, `api.h`, `utilities.c`, `snowball_runtime.h` from
  https://github.com/snowballstem/snowball `runtime/` at commit
  `2d2e312df56f2ede014a4ffb3e91e6dea43c24be` (2025-12-15), unmodified.
- `src_c/`: the generated UTF-8 stemmers (`stem_UTF_8_*.c` and `.h`) for that
  commit, as vendored by PostgreSQL in `src/backend/snowball/libstemmer` and
  `src/include/snowball/libstemmer` (PostgreSQL's README records the same
  Snowball commit). The only change from Snowball's `src_c/` output is the
  include of `snowball_runtime.h` without the `../runtime/` prefix. Nonstandard
  stemmers (for example `lovins`) are not included.

## stopwords/

Stopword lists from PostgreSQL `src/backend/snowball/stopwords/*.stop`
(PostgreSQL License; the lists originate from the Snowball project), copied
unchanged. They are embedded at build time, see
`src/analysis/gen_stopwords.cmake`.

`lucene_english.stop` is the 33-word English list that Lucene's
`EnglishAnalyzer.ENGLISH_STOP_WORDS_SET` defines (and Anserini uses by
default), written out one word per line, for the `lucene_english` analyzer.

## Test data

`test/unit/data/stem_<language>.tsv` holds about 250 evenly spaced word and
stem pairs per language, sampled from
https://github.com/snowballstem/snowball-data at commit
`0d84771e0b978df23bd6f9bf38299d7e5502e9ed` (2025-12-14), the version matching
the vendored stemmers. Newer snowball-data differs for German, French and
Spanish, because the stemmers changed after that commit.

## porter/

`porter.c` is Martin Porter's thread-safe ANSI C implementation of his
stemmer (Release 4, 25 Mar 2014), the stemmer part of
https://tartarus.org/martin/PorterStemmer/c_thread_safe.txt, unchanged. Terms
(https://tartarus.org/martin/PorterStemmer/): "All these encodings of the
algorithm can be used free of charge for any purpose." Lucene's
PorterStemFilter follows this implementation, including its three
departures from the published algorithm. `vts_porter.c` includes it with its
external names prefixed.

## Extended_Pictographic

The `kPictographic` ranges in `src/analysis/unicode.cc` are the
Extended_Pictographic=Yes code points of Unicode 15.1
(https://www.unicode.org/Public/15.1.0/ucd/emoji/emoji-data.txt), merged into
ranges. Unicode terms of use: https://www.unicode.org/terms_of_use.html


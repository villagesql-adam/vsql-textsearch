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

#include "vef/bm25_index.h"

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "query/query.h"
#include "query/text_matcher.h"
#include "scoring/bm25.h"
#include "vef/query_value.h"

namespace vts::vef {
namespace {

namespace vix = vts::index;
using KeyPartData = IndexScanKey::KeyPartData;

// Hits a scan collects per batch when the server gives no limit, and the
// largest batch.
constexpr uint32_t kDefaultBatch = 64;
constexpr uint32_t kMaxBatch = 1u << 16;
// Standalone scoring entries kept per thread; the oldest goes first.
constexpr size_t kMaxScoringEntries = 16;

bool fail(char *err, uint32_t err_len, const char *fmt, ...) {
  if (err == nullptr || err_len == 0) return true;
  int n = snprintf(err, err_len, "bm25: ");
  if (n < 0 || static_cast<uint32_t>(n) >= err_len) return true;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(err + n, err_len - n, fmt, ap);
  va_end(ap);
  return true;
}

bool fail(char *err, uint32_t err_len, const vix::Status &s) {
  return fail(err, err_len, "%s", s.message().c_str());
}

// The server's transaction services, through the index handle of the call.
class VefTrxOracle final : public vix::TrxOracle {
 public:
  explicit VefTrxOracle(const Index &index) : index_(index) {}

  bool is_visible(vix::ReadView read_view, vix::TrxId trx) const override {
    return index_.is_trx_visible(read_view, trx);
  }
  bool is_active(vix::TrxId trx) const override {
    return index_.is_transaction_active(trx);
  }

 private:
  Index index_;
};

// A column reference as a document key of the text index: 8 bytes,
// big-endian, so keys sort in reference order.
std::string encode_ref(IndexScanKey::KeyPartRef ref) {
  std::string key(8, '\0');
  for (int i = 7; i >= 0; i--) {
    key[i] = static_cast<char>(ref & 0xFF);
    ref >>= 8;
  }
  return key;
}

bool decode_ref(std::string_view key, IndexScanKey::KeyPartRef *ref) {
  if (key.size() != 8) return false;
  IndexScanKey::KeyPartRef r = 0;
  for (char c : key) r = (r << 8) | static_cast<uint8_t>(c);
  *ref = r;
  return true;
}

// The document key of a key value: its column reference.
bool key_ref_of(const Index &index, const KeyPartData &key, std::string *out,
                char *err, uint32_t err_len) {
  IndexScanKey::KeyPartRef ref = 0;
  if (index.get_key_ref(0, key, &ref)) {
    return fail(err, err_len, "no column reference: %s", index.get_error());
  }
  *out = encode_ref(ref);
  return false;
}

Index::StorageRef encode_storage_ref(Space::Ref space, Page::Ref meta) {
  return (static_cast<Index::StorageRef>(space) << 32) |
         static_cast<Index::StorageRef>(meta);
}

// The options given to CREATE INDEX; the defaults if there are none.
bool index_options(const Index &index, Bm25Options *options, char *err,
                   uint32_t err_len) {
  if (const Bm25Options *o = index.options<Bm25Options>(); o != nullptr) {
    *options = *o;
    return false;
  }
  return Bm25Options::parse(nullptr, 0, options, err, err_len);
}

std::string index_id(Space::Ref space, Page::Ref root) {
  return std::to_string(space) + ":" + std::to_string(root);
}

// Loaded indexes by id. An index leaves it before its storage goes away,
// under the same mutex the maintenance functions hold while they work.
std::mutex g_registry_mutex;
std::map<std::string, Bm25Index *, std::less<>> g_registry;

void unregister_index(Bm25Index *bi) {
  std::lock_guard lock(g_registry_mutex);
  std::erase_if(g_registry, [bi](const auto &e) { return e.second == bi; });
}

// Opens the index stored at meta_page into bi, with the settings recorded
// in its root page.
bool open_index(Bm25Index *bi, Space::Ref space, Page::Ref meta_page,
                char *err, uint32_t err_len) {
  IndexMeta meta;
  vix::Status s = bi->storage.open(space, meta_page, &meta);
  if (!s.is_ok()) return fail(err, err_len, s);

  std::string error;
  std::unique_ptr<analysis::Analyzer> analyzer =
      analysis::Analyzer::create(meta.analyzer_spec, &error);
  if (analyzer == nullptr) {
    return fail(err, err_len,
                "the index was built with analyzer '%s', which this version "
                "cannot create: %s",
                meta.analyzer_spec.c_str(), error.c_str());
  }
  vix::IndexOptions options;
  options.bm25.k1 = meta.k1;
  options.bm25.b = meta.b;
  options.memtable_max_docs = meta.memtable_docs;
  options.segments_per_level = meta.segments_per_level;
  std::unique_ptr<vix::TextIndex> text;
  s = vix::TextIndex::open(analyzer.get(), options, &bi->storage, nullptr,
                           &text);
  if (!s.is_ok()) return fail(err, err_len, s);

  bi->space = space;
  bi->meta_page = meta_page;
  bi->analyzer = std::move(analyzer);
  bi->text = std::move(text);
  std::lock_guard lock(g_registry_mutex);
  g_registry[index_id(space, meta_page)] = bi;
  return false;
}

bool check_index(const Index &index, char *err, uint32_t err_len) {
  if (index.get_num_key_cols() != 1) {
    return fail(err, err_len, "a bm25 index takes exactly one column");
  }
  return false;
}

// What standalone_score() needs from an open scan.
struct ScoringEntry {
  uint64_t id;
  std::string query;
  std::shared_ptr<const analysis::Analyzer> analyzer;
  scoring::Bm25Params params;
  scoring::CollectionStats stats;
  std::vector<query::QueryTerm> terms;
  std::vector<uint64_t> doc_freq;
};

thread_local std::vector<ScoringEntry> tl_scoring;
thread_local uint64_t tl_next_scoring_id = 1;

struct Cursor {
  Cursor(const Index &index, Bm25Index *bi) : oracle(index), bi(bi) {}

  // Moves to the next hit.
  bool advance(bool *eof, char *err, uint32_t err_len) {
    vix::Status s = scan->next(&hit, eof);
    if (!s.is_ok()) return fail(err, err_len, s);
    has_hit = !*eof;
    if (has_hit) {
      if (!decode_ref(hit.pk, &ref)) {
        return fail(err, err_len, "corrupt document key in the index");
      }
    }
    return false;
  }

  VefTrxOracle oracle;
  Bm25Index *bi;
  std::string query;
  bool locking = false;
  std::unique_ptr<vix::Scan> scan;
  vix::Hit hit;
  bool has_hit = false;
  IndexScanKey::KeyPartRef ref = 0;
  uint64_t scoring_id = 0;
};

}  // namespace

bool Bm25Options::parse(const Index::Parameter *params, uint32_t count,
                        Bm25Options *out, char *err, uint32_t err_len) {
  std::memset(out, 0, sizeof(*out));
  std::snprintf(out->analyzer, sizeof(out->analyzer), "%s", "english");
  const scoring::Bm25Params defaults;
  out->k1 = defaults.k1;
  out->b = defaults.b;
  out->memtable_docs = vix::IndexOptions{}.memtable_max_docs;
  out->segments_per_level = vix::IndexOptions{}.segments_per_level;

  auto lower = [](const char *s) {
    std::string r(s == nullptr ? "" : s);
    for (char &c : r) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return r;
  };
  auto number = [&](const char *key, const char *value, double *out_value) {
    if (value == nullptr || *value == '\0') {
      return !fail(err, err_len, "option %s needs a number", key);
    }
    errno = 0;
    char *end = nullptr;
    const double v = std::strtod(value, &end);
    if (errno != 0 || end == value || *end != '\0') {
      return !fail(err, err_len, "option %s: '%s' is not a number", key,
                   value);
    }
    *out_value = v;
    return true;
  };

  auto whole = [&](const char *key, const char *value, uint64_t min,
                   uint64_t max, uint64_t *out_value) {
    errno = 0;
    char *end = nullptr;
    const unsigned long long v =
        value == nullptr ? 0 : std::strtoull(value, &end, 10);
    if (value == nullptr || errno != 0 || end == value || *end != '\0' ||
        v < min || v > max) {
      return !fail(err, err_len,
                   "option %s must be a whole number from %llu to %llu", key,
                   static_cast<unsigned long long>(min),
                   static_cast<unsigned long long>(max));
    }
    *out_value = v;
    return true;
  };

  for (uint32_t i = 0; i < count; i++) {
    const std::string key = lower(params[i].key);
    const char *value = params[i].value;
    if (key == "analyzer") {
      std::string error;
      if (value == nullptr ||
          analysis::Analyzer::create(value, &error) == nullptr) {
        return fail(err, err_len, "option analyzer: %s",
                    value == nullptr ? "needs a name" : error.c_str());
      }
      if (std::strlen(value) >= sizeof(out->analyzer)) {
        return fail(err, err_len, "option analyzer: value too long");
      }
      std::snprintf(out->analyzer, sizeof(out->analyzer), "%s", value);
    } else if (key == "k1") {
      if (!number("k1", value, &out->k1)) return true;
    } else if (key == "b") {
      if (!number("b", value, &out->b)) return true;
    } else if (key == "memtable_docs") {
      if (!whole("memtable_docs", value, 1, Bm25Options::kMaxMemtableDocs,
                 &out->memtable_docs)) {
        return true;
      }
    } else if (key == "segments_per_level") {
      if (!whole("segments_per_level", value, 2,
                 Bm25Options::kMaxSegmentsPerLevel,
                 &out->segments_per_level)) {
        return true;
      }
    } else {
      return fail(err, err_len,
                  "unknown option '%s' (expected analyzer, k1, b, "
                  "memtable_docs or segments_per_level)",
                  key.c_str());
    }
  }
  const scoring::Bm25Params p{out->k1, out->b};
  if (!p.valid()) {
    return fail(err, err_len, "k1 must be in [%g, %g] and b in [%g, %g]",
                scoring::Bm25Params::kMinK1, scoring::Bm25Params::kMaxK1,
                scoring::Bm25Params::kMinB, scoring::Bm25Params::kMaxB);
  }
  return false;
}

bool create(StorageCtx *ctx, const Index &index, Space::Ref space_ref,
            Segment::TrxRef trx_ref, char *err, uint32_t err_len) {
  if (check_index(index, err, err_len)) return true;
  Bm25Options options;
  if (index_options(index, &options, err, err_len)) return true;

  std::string error;
  const std::unique_ptr<analysis::Analyzer> analyzer =
      analysis::Analyzer::create(options.analyzer, &error);
  if (analyzer == nullptr) return fail(err, err_len, "%s", error.c_str());
  const IndexMeta meta{analyzer->spec().to_string(), options.k1, options.b,
                       options.memtable_docs, options.segments_per_level};

  Page::Ref meta_page = Page::INVALID_REF;
  vix::Status s = PageStorage::create(space_ref, trx_ref, meta, &meta_page);
  if (!s.is_ok()) return fail(err, err_len, s);
  if (open_index(ctx->user(), space_ref, meta_page, err, err_len)) {
    (void)Segment::drop(space_ref, trx_ref, meta_page);
    return true;
  }
  ctx->set_ref(encode_storage_ref(space_ref, meta_page));
  return false;
}

bool drop(StorageCtx *ctx, const Index & /*index*/, Segment::TrxRef trx_ref,
          char *err, uint32_t err_len) {
  Bm25Index *bi = ctx->user();
  unregister_index(bi);
  bi->text.reset();
  if (Segment::drop(bi->space, trx_ref, bi->meta_page) !=
      vsql::preview_storage::Error::SUCCESS) {
    const std::string_view detail = vsql::preview_storage::last_error();
    return fail(err, err_len, "drop segment: %.*s",
                static_cast<int>(detail.size()), detail.data());
  }
  bi->meta_page = Page::INVALID_REF;
  return false;
}

bool load(StorageCtx *ctx, const Index &index, Index::StorageRef storage_ref,
          char *err, uint32_t err_len) {
  if (check_index(index, err, err_len)) return true;
  const auto space = static_cast<Space::Ref>(storage_ref >> 32);
  const auto meta_page = static_cast<Page::Ref>(storage_ref & 0xFFFFFFFFu);
  if (open_index(ctx->user(), space, meta_page, err, err_len)) return true;
  ctx->set_ref(storage_ref);
  return false;
}

bool insert(StorageCtx *ctx, const Index &index, Segment::TrxRef trx_ref,
            KeyPartData *key_columns, KeyPartData * /*pkey_columns*/,
            IndexScanKey::KeyPartRef * /*key_ref*/, char *err,
            uint32_t err_len) {
  // NULL is not indexed.
  if (key_columns == nullptr || key_columns[0].data == nullptr) return false;
  std::string key;
  if (key_ref_of(index, key_columns[0], &key, err, err_len)) return true;
  // DOC is this extension's own type, so the index reads its values itself.
  std::string_view text;
  if (!key_doc_text(key_columns[0].data, key_columns[0].length, &text)) {
    return fail(err, err_len, "invalid DOC value");
  }
  vix::Status s = ctx->user()->text->insert(text, key, trx_ref);
  return s.is_ok() ? false : fail(err, err_len, s);
}

bool mark_delete(StorageCtx *ctx, const Index &index, Segment::TrxRef trx_ref,
                 IndexScanKey::KeyPartRef * /*key_ref*/,
                 KeyPartData *key_columns, KeyPartData * /*pkey_columns*/,
                 bool delete_mark, char *err, uint32_t err_len) {
  if (key_columns == nullptr || key_columns[0].data == nullptr) return false;
  std::string key;
  if (key_ref_of(index, key_columns[0], &key, err, err_len)) return true;
  vix::Status s = ctx->user()->text->mark_delete(key, trx_ref, delete_mark);
  return s.is_ok() ? false : fail(err, err_len, s);
}

bool purge(StorageCtx *ctx, const Index &index, Segment::TrxRef trx_ref,
           IndexScanKey::KeyPartRef * /*key_ref*/, KeyPartData *key_columns,
           KeyPartData * /*pkey_columns*/, char *err, uint32_t err_len) {
  if (key_columns == nullptr || key_columns[0].data == nullptr) return false;
  std::string key;
  if (key_ref_of(index, key_columns[0], &key, err, err_len)) return true;
  const VefTrxOracle oracle(index);
  vix::Status s = ctx->user()->text->purge(key, trx_ref, oracle);
  return s.is_ok() ? false : fail(err, err_len, s);
}

// The verifier of a filtered scan: keeps a hit if its document's text, read
// from the column store by its column reference, matches matcher. The scan
// calls it only for hits postings cannot decide (phrases), and counts them.
vix::KeyFilter doc_filter(const Index &index,
                          std::shared_ptr<const query::TextMatcher> matcher) {
  return [index, matcher](std::string_view key, bool *keep) {
    IndexScanKey::KeyPartRef ref = 0;
    if (!decode_ref(key, &ref)) {
      return vix::Status::error("corrupt document key in the index");
    }
    std::vector<unsigned char> buffer(index.get_max_col_len(0));
    KeyPartData data{buffer.data(), static_cast<uint32_t>(buffer.size())};
    if (index.get_key_data(0, ref, &data)) {
      return vix::Status::error(std::string("reading a document: ") +
                                index.get_error());
    }
    std::string_view text;
    if (!key_doc_text(data.data, data.length, &text)) {
      return vix::Status::error("invalid DOC value in the column store");
    }
    *keep = matcher->matches(text);
    return vix::Status::ok();
  };
}

bool begin(StorageCtx *ctx, const Index &index, MtrCtx::Ref /*mctx*/,
           const IndexScanDesc &scan_desc, Index::Cursor *cursor, bool *eof,
           char *err, uint32_t err_len) {
  *cursor = nullptr;
  *eof = true;
  if (scan_desc.reverse()) {
    return fail(err, err_len, "descending scans are not supported");
  }
  if (scan_desc.num_keys() != 1) {
    return fail(err, err_len, "expected one scan key, got %u",
                scan_desc.num_keys());
  }
  const IndexScanKey key = scan_desc[0];
  if (key.profile_function_id() != kFnBm25Distance) {
    return fail(err, err_len, "unknown profile function %u",
                key.profile_function_id());
  }
  if (key.num_columns() != 1 || !key.is_bounded() || key[0].data == nullptr) {
    return fail(err, err_len, "expected a query in the scan key");
  }

  Bm25Index *bi = ctx->user();
  std::unique_ptr<Cursor> c(new (std::nothrow) Cursor(index, bi));
  if (c == nullptr) return fail(err, err_len, "out of memory");
  // The server converts the query to the column's type, DOC.
  std::string_view value;
  QueryValue parts;
  if (!key_doc_text(key[0].data, key[0].length, &value) ||
      !decode_query_value(value, &parts)) {
    return fail(err, err_len, "invalid query in the scan key");
  }
  c->query = std::string(parts.text);
  c->locking = scan_desc.needs_trx_ref();
  // The filter: decided from postings in the scan, and for what postings
  // cannot decide (phrases), checked against the document's text.
  std::shared_ptr<const query::TextMatcher> matcher;
  if (parts.filter) {
    std::string error;
    std::optional<query::TextMatcher> parsed =
        query::TextMatcher::parse(bi->analyzer, *parts.filter, &error);
    if (!parsed) return fail(err, err_len, "filter: %s", error.c_str());
    matcher = std::make_shared<const query::TextMatcher>(std::move(*parsed));
  }

  // An exact limit is all the server reads. Otherwise rows past the limit
  // may be filtered out, so start larger; the scan computes more as needed.
  const uint32_t limit = scan_desc.limit();
  uint32_t batch;
  if (limit == 0) {
    batch = kDefaultBatch;
  } else if (scan_desc.is_limit_exact()) {
    batch = std::min(limit, kMaxBatch);
  } else {
    batch = std::min(std::max(limit, kDefaultBatch), kMaxBatch);
  }
  c->scan = bi->text->scan(
      c->query, scan_desc.read_view(), c->oracle, batch,
      matcher ? &matcher->query() : nullptr,
      matcher ? doc_filter(index, matcher) : vix::KeyFilter{});

  ScoringEntry entry;
  entry.id = tl_next_scoring_id++;
  entry.query = c->query;
  entry.analyzer = bi->analyzer;
  entry.params = bi->text->options().bm25;
  entry.stats = c->scan->stats();
  entry.terms = c->scan->terms();
  for (size_t i = 0; i < entry.terms.size(); i++) {
    entry.doc_freq.push_back(c->scan->doc_freq(i));
  }
  if (tl_scoring.size() >= kMaxScoringEntries) {
    tl_scoring.erase(tl_scoring.begin());
  }
  c->scoring_id = entry.id;
  tl_scoring.push_back(std::move(entry));

  if (c->advance(eof, err, err_len)) {
    std::erase_if(tl_scoring, [&](const ScoringEntry &e) {
      return e.id == c->scoring_id;
    });
    return true;
  }
  *cursor = c.release();
  return false;
}

bool position(Index::Cursor cursor, Index::CursorOp op, bool *eof, char *err,
              uint32_t err_len) {
  auto *c = static_cast<Cursor *>(cursor);
  if (op != Index::CursorOp::Next) {
    return fail(err, err_len, "only forward scans are supported");
  }
  if (!c->has_hit) {
    *eof = true;
    return false;
  }
  return c->advance(eof, err, err_len);
}

bool fetch(Index::Cursor cursor, IndexScanKey::KeyPartRef *key_ref,
           IndexScanKey::KeyPartRef *key_column_refs,
           KeyPartData * /*key_columns*/, KeyPartData * /*pkey_columns*/,
           Segment::TrxRef *trx_ref, char *err, uint32_t err_len) {
  const auto *c = static_cast<const Cursor *>(cursor);
  if (!c->has_hit) return fail(err, err_len, "fetch past the end of the scan");
  // The column reference: the server reads the value from the column store
  // and the primary key from its mapping B-tree.
  if (key_ref != nullptr) *key_ref = c->ref;
  if (key_column_refs != nullptr) key_column_refs[0] = c->ref;
  if (trx_ref != nullptr) *trx_ref = c->locking ? c->hit.ins_trx : 0;
  return false;
}

bool validate(Index::Cursor cursor, Segment::TrxRef trx_ref, bool *valid,
              char *err, uint32_t err_len) {
  const auto *c = static_cast<const Cursor *>(cursor);
  *valid = false;
  if (!c->has_hit) {
    return fail(err, err_len, "validate past the end of the scan");
  }
  *valid = c->bi->text->validate(c->hit, trx_ref);
  return false;
}

bool save(Index::Cursor /*cursor*/, char * /*err*/, uint32_t /*err_len*/) {
  // The cursor holds no page latch between calls: nothing to detach.
  return false;
}

bool restore(Index::Cursor cursor, MtrCtx::Ref /*mctx*/, bool *eof,
             char * /*err*/, uint32_t /*err_len*/) {
  const auto *c = static_cast<const Cursor *>(cursor);
  *eof = !c->has_hit;
  return false;
}

void end(Index::Cursor *cursor) {
  auto *c = static_cast<Cursor *>(*cursor);
  if (c != nullptr) {
    std::erase_if(tl_scoring, [c](const ScoringEntry &e) {
      return e.id == c->scoring_id;
    });
  }
  delete c;
  *cursor = nullptr;
}

bool standalone_score(std::string_view doc, std::string_view query,
                      double *score, std::string *error) {
  const ScoringEntry *entry = nullptr;
  for (auto it = tl_scoring.rbegin(); it != tl_scoring.rend(); ++it) {
    if (it->query == query) {
      entry = &*it;
      break;
    }
  }
  if (entry == nullptr) {
    *error =
        "bm25_distance() needs the index statistics: use it in a query "
        "ordered by bm25_distance() on a bm25-indexed column, with the same "
        "query text";
    return false;
  }

  std::map<std::string, uint32_t, std::less<>> tf;
  uint32_t length = 0;
  entry->analyzer->analyze(doc, [&](const analysis::Token &t) {
    auto it = tf.find(t.term);
    if (it == tf.end()) it = tf.emplace(std::string(t.term), 0).first;
    it->second++;
    length++;
  });
  // Terms in query order, as the scan adds them, so the score is
  // bit-identical to the one that ranked the row.
  double sum = 0.0;
  for (size_t i = 0; i < entry->terms.size(); i++) {
    const auto it = tf.find(entry->terms[i].term);
    if (it == tf.end()) continue;
    const scoring::TermScorer scorer(entry->params, entry->stats,
                                     entry->doc_freq[i],
                                     entry->terms[i].count);
    sum += scorer.score(it->second, scoring::encode_length(length));
  }
  *score = sum;
  return true;
}

Bm25Index::~Bm25Index() { unregister_index(this); }

namespace {

void json_string(std::string *out, std::string_view v) {
  out->push_back('"');
  for (const char c : v) {
    switch (c) {
      case '"':
        out->append("\\\"");
        break;
      case '\\':
        out->append("\\\\");
        break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out->append(buf);
        } else {
          out->push_back(c);
        }
    }
  }
  out->push_back('"');
}

// REQUIRES: g_registry_mutex held.
std::string status_json(const std::string &id, const Bm25Index &bi) {
  const vix::IndexOptions &o = bi.text->options();
  const vix::IndexStatus st = bi.text->status();
  std::string out = "{\"id\": ";
  json_string(&out, id);
  out += ", \"space\": " + std::to_string(bi.space);
  out += ", \"analyzer\": ";
  json_string(&out, bi.analyzer->spec().to_string());
  char numbers[128];
  std::snprintf(numbers, sizeof(numbers), ", \"k1\": %g, \"b\": %g", o.bm25.k1,
                o.bm25.b);
  out += numbers;
  out += ", \"memtable_docs\": " + std::to_string(o.memtable_max_docs);
  out += ", \"segments_per_level\": " + std::to_string(o.segments_per_level);
  out += ", \"live_versions\": " + std::to_string(st.live_versions);
  out += ", \"total_length\": " + std::to_string(st.total_length);
  out += ", \"memtable\": " + std::to_string(st.memtable_docs);
  out += ", \"segments\": [";
  for (size_t i = 0; i < st.segments.size(); i++) {
    if (i > 0) out += ", ";
    out += "{\"level\": " + std::to_string(st.segments[i].level) +
           ", \"docs\": " + std::to_string(st.segments[i].docs) +
           ", \"live\": " + std::to_string(st.segments[i].live_docs) + "}";
  }
  out += "], \"filter\": {\"candidates\": " +
         std::to_string(st.filter.candidates) +
         ", \"rejected_by_postings\": " +
         std::to_string(st.filter.rejected_by_postings) +
         ", \"verified\": " + std::to_string(st.filter.verified) +
         ", \"rejected_by_verifier\": " +
         std::to_string(st.filter.rejected_by_verifier) + "}}";
  return out;
}

// Runs op on the index with that id, then returns its status.
template <typename Op>
bool with_index(std::string_view id, Op op, std::string *json,
                std::string *error) {
  std::lock_guard lock(g_registry_mutex);
  const auto it = g_registry.find(id);
  if (it == g_registry.end() || it->second->text == nullptr) {
    *error = "no loaded bm25 index with id '" + std::string(id) +
             "' (see bm25_indexes())";
    return false;
  }
  const vix::Status s = op(*it->second->text);
  if (!s.is_ok()) {
    *error = s.message();
    return false;
  }
  *json = status_json(it->first, *it->second);
  return true;
}

}  // namespace

std::string all_index_status() {
  std::lock_guard lock(g_registry_mutex);
  std::string out = "[";
  bool first = true;
  for (const auto &[id, bi] : g_registry) {
    if (bi->text == nullptr) continue;
    if (!first) out += ", ";
    first = false;
    out += status_json(id, *bi);
  }
  out += "]";
  return out;
}

bool index_status(std::string_view id, std::string *json, std::string *error) {
  return with_index(
      id, [](vix::TextIndex &) { return vix::Status::ok(); }, json, error);
}

bool spill_index(std::string_view id, std::string *json, std::string *error) {
  return with_index(
      id, [](vix::TextIndex &t) { return t.spill(); }, json, error);
}

bool merge_index(std::string_view id, std::string *json, std::string *error) {
  return with_index(
      id, [](vix::TextIndex &t) { return t.merge(); }, json, error);
}

}  // namespace vts::vef

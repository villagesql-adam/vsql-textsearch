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

#include "index/doc_record.h"

#include <limits>
#include <utility>

namespace vts::index {
namespace {

constexpr uint8_t kFormatVersion = 2;
constexpr size_t kHeaderSize = 18;

void put_u64(std::string *out, uint64_t v) {
  for (int i = 0; i < 8; i++) out->push_back(static_cast<char>(v >> (8 * i)));
}

uint64_t get_u64(std::string_view in) {
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) {
    v |= uint64_t{static_cast<uint8_t>(in[i])} << (8 * i);
  }
  return v;
}

void put_varint(std::string *out, uint64_t v) {
  while (v >= 0x80) {
    out->push_back(static_cast<char>((v & 0x7f) | 0x80));
    v >>= 7;
  }
  out->push_back(static_cast<char>(v));
}

bool get_varint(std::string_view *in, uint64_t *v) {
  uint64_t result = 0;
  for (int shift = 0; shift < 64; shift += 7) {
    if (in->empty()) return false;
    const uint8_t b = static_cast<uint8_t>(in->front());
    in->remove_prefix(1);
    // The tenth byte may only carry the top bit of a 64-bit value.
    if (shift == 63 && b > 1) return false;
    result |= uint64_t{b & 0x7fu} << shift;
    if ((b & 0x80) == 0) {
      *v = result;
      return true;
    }
  }
  return false;
}

bool get_u32_varint(std::string_view *in, uint32_t *v) {
  uint64_t wide;
  if (!get_varint(in, &wide) || wide > std::numeric_limits<uint32_t>::max()) {
    return false;
  }
  *v = static_cast<uint32_t>(wide);
  return true;
}

bool get_string(std::string_view *in, std::string *out) {
  uint64_t size;
  if (!get_varint(in, &size) || size > in->size()) return false;
  out->assign(in->substr(0, size));
  in->remove_prefix(size);
  return true;
}

Status corrupt(const char *what) {
  return Status::error(std::string("corrupt document record: ") + what);
}

}  // namespace

std::string encode_doc_record(const DocRecord &record) {
  std::string out = encode_record_flags(record.dead);
  put_u64(&out, record.ins_trx);
  put_u64(&out, record.del_trx);
  out.push_back(static_cast<char>(kFormatVersion));
  put_varint(&out, record.length);
  put_varint(&out, record.pk.size());
  out.append(record.pk);
  put_varint(&out, record.terms.size());
  for (const RecordTerm &t : record.terms) {
    put_varint(&out, t.term.size());
    out.append(t.term);
    put_varint(&out, t.positions.size());
    uint32_t previous = 0;
    for (uint32_t p : t.positions) {
      put_varint(&out, p - previous);
      previous = p;
    }
  }
  return out;
}

Status decode_doc_record(std::string_view bytes, DocRecord *record) {
  if (bytes.size() < kHeaderSize) return corrupt("too short");
  const uint8_t flags = static_cast<uint8_t>(bytes[kRecordFlagsOffset]);
  if ((flags & ~kRecordDead) != 0) return corrupt("unknown flags");
  if (static_cast<uint8_t>(bytes[17]) != kFormatVersion) {
    return corrupt("unknown format version");
  }
  DocRecord r;
  r.dead = (flags & kRecordDead) != 0;
  r.ins_trx = get_u64(bytes.substr(1));
  r.del_trx = get_u64(bytes.substr(kRecordDelTrxOffset));

  std::string_view in = bytes.substr(kHeaderSize);
  uint64_t term_count;
  if (!get_u32_varint(&in, &r.length)) return corrupt("bad length");
  if (!get_string(&in, &r.pk)) return corrupt("bad document key");
  if (!get_varint(&in, &term_count) || term_count > in.size()) {
    return corrupt("bad term count");
  }
  r.terms.resize(term_count);
  for (size_t i = 0; i < term_count; i++) {
    RecordTerm &t = r.terms[i];
    if (!get_string(&in, &t.term) || t.term.empty()) return corrupt("bad term");
    if (i > 0 && !(r.terms[i - 1].term < t.term)) {
      return corrupt("terms out of order");
    }
    uint64_t tf;
    if (!get_varint(&in, &tf) || tf == 0 || tf > in.size()) {
      return corrupt("bad term frequency");
    }
    t.positions.resize(tf);
    uint32_t position = 0;
    for (uint32_t &p : t.positions) {
      uint32_t delta;
      if (!get_u32_varint(&in, &delta) ||
          delta > std::numeric_limits<uint32_t>::max() - position) {
        return corrupt("bad position");
      }
      position += delta;
      p = position;
    }
  }
  if (!in.empty()) return corrupt("trailing bytes");
  *record = std::move(r);
  return Status::ok();
}

std::string encode_record_flags(bool dead) {
  return std::string(1, static_cast<char>(dead ? kRecordDead : 0));
}

std::string encode_record_trx(TrxId trx) {
  std::string out;
  put_u64(&out, trx);
  return out;
}

}  // namespace vts::index

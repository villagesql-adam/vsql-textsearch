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

#include "index/manifest.h"

#include "index/bytes.h"

namespace vts::index {
namespace {

// Layout: magic u32, version u8, then varints: log, memtable base, segment
// count, per segment (blob, first, last, docs, level).
constexpr uint32_t kMagic = 0x464E4D56;  // "VMNF"
constexpr uint8_t kVersion = 2;

Status corrupt(const char *what) {
  return Status::error(std::string("index manifest is corrupt: ") + what);
}

}  // namespace

std::string encode_manifest(const Manifest &manifest) {
  std::string out;
  bytes::put_u32(&out, kMagic);
  bytes::put_u8(&out, kVersion);
  bytes::put_varint(&out, manifest.log);
  bytes::put_varint(&out, manifest.memtable_base);
  bytes::put_varint(&out, manifest.segments.size());
  for (const Manifest::SegmentEntry &s : manifest.segments) {
    bytes::put_varint(&out, s.blob);
    bytes::put_varint(&out, s.first);
    bytes::put_varint(&out, s.last);
    bytes::put_varint(&out, s.docs);
    bytes::put_varint(&out, s.level);
  }
  return out;
}

Status decode_manifest(std::string_view in, Manifest *manifest) {
  bytes::Reader r(in);
  uint32_t magic;
  uint8_t version;
  if (!r.u32(&magic) || magic != kMagic) return corrupt("bad magic");
  if (!r.u8(&version) || version != kVersion) return corrupt("bad version");
  Manifest m;
  uint64_t count;
  if (!r.varint(&m.log) || !r.varint(&m.memtable_base) ||
      !r.varint(&count) || count > r.remaining()) {
    return corrupt("bad header");
  }
  for (uint64_t i = 0; i < count; i++) {
    Manifest::SegmentEntry s;
    uint64_t level;
    if (!r.varint(&s.blob) || !r.varint(&s.first) || !r.varint(&s.last) ||
        !r.varint(&s.docs) || !r.varint(&level) || level > 64) {
      return corrupt("bad segment entry");
    }
    s.level = static_cast<uint32_t>(level);
    if (s.first > s.last || s.docs == 0 || s.docs - 1 > s.last - s.first) {
      return corrupt("bad segment range");
    }
    if (!m.segments.empty() && m.segments.back().last >= s.first) {
      return corrupt("segment ranges overlap or are out of order");
    }
    if (s.last >= m.memtable_base) {
      return corrupt("segment range reaches the memtable");
    }
    m.segments.push_back(s);
  }
  if (!r.empty()) return corrupt("trailing bytes");
  *manifest = std::move(m);
  return Status::ok();
}

}  // namespace vts::index

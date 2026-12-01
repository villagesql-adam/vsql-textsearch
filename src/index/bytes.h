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

// Little-endian integers and LEB128 varints, for the index's stored formats.

#ifndef VTS_INDEX_BYTES_H
#define VTS_INDEX_BYTES_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace vts::index::bytes {

inline void put_u8(std::string *out, uint8_t v) {
  out->push_back(static_cast<char>(v));
}

inline void put_u16(std::string *out, uint16_t v) {
  for (int i = 0; i < 2; i++) out->push_back(static_cast<char>(v >> (8 * i)));
}

inline void put_u32(std::string *out, uint32_t v) {
  for (int i = 0; i < 4; i++) out->push_back(static_cast<char>(v >> (8 * i)));
}

inline void put_u64(std::string *out, uint64_t v) {
  for (int i = 0; i < 8; i++) out->push_back(static_cast<char>(v >> (8 * i)));
}

inline void put_varint(std::string *out, uint64_t v) {
  while (v >= 0x80) {
    out->push_back(static_cast<char>((v & 0x7f) | 0x80));
    v >>= 7;
  }
  out->push_back(static_cast<char>(v));
}

// Fixed-width reads; p must hold enough bytes.
inline uint16_t get_u16(const char *p) {
  return static_cast<uint16_t>(static_cast<uint8_t>(p[0]) |
                               (static_cast<uint8_t>(p[1]) << 8));
}

inline uint32_t get_u32(const char *p) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) {
    v |= uint32_t{static_cast<uint8_t>(p[i])} << (8 * i);
  }
  return v;
}

inline uint64_t get_u64(const char *p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) {
    v |= uint64_t{static_cast<uint8_t>(p[i])} << (8 * i);
  }
  return v;
}

// A cursor over bytes that fails instead of reading past the end.
class Reader {
 public:
  explicit Reader(std::string_view in) : in_(in) {}

  bool u8(uint8_t *v) {
    if (in_.size() < 1) return false;
    *v = static_cast<uint8_t>(in_[0]);
    in_.remove_prefix(1);
    return true;
  }
  bool u16(uint16_t *v) {
    if (in_.size() < 2) return false;
    *v = get_u16(in_.data());
    in_.remove_prefix(2);
    return true;
  }
  bool u32(uint32_t *v) {
    if (in_.size() < 4) return false;
    *v = get_u32(in_.data());
    in_.remove_prefix(4);
    return true;
  }
  bool u64(uint64_t *v) {
    if (in_.size() < 8) return false;
    *v = get_u64(in_.data());
    in_.remove_prefix(8);
    return true;
  }
  bool varint(uint64_t *v) {
    uint64_t result = 0;
    for (int shift = 0; shift < 64; shift += 7) {
      if (in_.empty()) return false;
      const uint8_t b = static_cast<uint8_t>(in_.front());
      in_.remove_prefix(1);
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
  bool bytes(size_t n, std::string_view *out) {
    if (in_.size() < n) return false;
    *out = in_.substr(0, n);
    in_.remove_prefix(n);
    return true;
  }

  bool empty() const { return in_.empty(); }
  size_t remaining() const { return in_.size(); }

 private:
  std::string_view in_;
};

}  // namespace vts::index::bytes

#endif  // VTS_INDEX_BYTES_H

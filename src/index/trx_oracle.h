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

#ifndef VTS_INDEX_TRX_ORACLE_H
#define VTS_INDEX_TRX_ORACLE_H

#include <cstdint>

namespace vts::index {

using TrxId = uint64_t;

// An InnoDB read view, passed through opaquely. nullptr means a locking
// read, which has none.
using ReadView = const void *;

// What the index asks the server about transactions. The VEF layer forwards
// these to the index ABI (trx_is_visible_fn, trx_is_active_fn).
class TrxOracle {
 public:
  virtual ~TrxOracle() = default;

  // True if trx's changes are visible under read_view (never nullptr).
  // A rolled-back transaction counts as visible once it has ended, as in
  // InnoDB; the index must remove what such a transaction inserted.
  virtual bool is_visible(ReadView read_view, TrxId trx) const = 0;

  // True if trx is still active. True may already be stale; false is final.
  // Must not be called while holding page latches.
  virtual bool is_active(TrxId trx) const = 0;
};

}  // namespace vts::index

#endif  // VTS_INDEX_TRX_ORACLE_H

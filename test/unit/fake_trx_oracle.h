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

#ifndef VTS_TEST_UNIT_FAKE_TRX_ORACLE_H
#define VTS_TEST_UNIT_FAKE_TRX_ORACLE_H

#include <memory>
#include <mutex>
#include <set>

#include "index/trx_oracle.h"

namespace vts::index::test {

// A read view: the transactions whose changes it sees.
struct FakeReadView {
  std::set<TrxId> visible;
};

// Transactions as InnoDB treats them: a read view sees the transactions
// that had ended when it was created (committed, or rolled back and undone)
// and its own transaction.
class FakeTrxOracle final : public TrxOracle {
 public:
  TrxId begin() {
    std::lock_guard lock(mutex_);
    const TrxId trx = next_++;
    active_.insert(trx);
    return trx;
  }

  // Commit, or the end of a rollback once its changes are undone.
  void end(TrxId trx) {
    std::lock_guard lock(mutex_);
    active_.erase(trx);
    ended_.insert(trx);
  }

  std::unique_ptr<FakeReadView> read_view(TrxId own = 0) const {
    std::lock_guard lock(mutex_);
    auto view = std::make_unique<FakeReadView>();
    view->visible = ended_;
    if (own != 0) view->visible.insert(own);
    return view;
  }

  bool is_visible(ReadView read_view, TrxId trx) const override {
    return static_cast<const FakeReadView *>(read_view)->visible.contains(trx);
  }

  bool is_active(TrxId trx) const override {
    std::lock_guard lock(mutex_);
    return active_.contains(trx);
  }

  // Transactions not yet ended. After a crash, recovery rolls these back.
  std::set<TrxId> active() const {
    std::lock_guard lock(mutex_);
    return active_;
  }

 private:
  mutable std::mutex mutex_;
  TrxId next_ = 100;
  std::set<TrxId> active_;
  std::set<TrxId> ended_;
};

}  // namespace vts::index::test

#endif  // VTS_TEST_UNIT_FAKE_TRX_ORACLE_H

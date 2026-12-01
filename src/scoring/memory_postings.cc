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

#include "scoring/memory_postings.h"

#include <algorithm>
#include <stdexcept>

namespace vts::scoring {

class MemoryPostingCursor final : public PostingCursor {
 public:
  explicit MemoryPostingCursor(const MemoryPostings &list) : list_(list) {}

  DocId doc() const override {
    return pos_ < list_.postings_.size() ? list_.postings_[pos_].doc
                                         : kNoMoreDocs;
  }

  void next() override {
    if (pos_ < list_.postings_.size()) pos_++;
  }

  void advance(DocId target) override {
    if (doc() >= target) return;
    const auto &p = list_.postings_;
    pos_ = static_cast<size_t>(
        std::lower_bound(p.begin() + static_cast<std::ptrdiff_t>(pos_),
                         p.end(), target,
                         [](const Posting &posting, DocId t) {
                           return posting.doc < t;
                         }) -
        p.begin());
  }

  uint32_t tf() const override { return list_.postings_[pos_].tf; }
  uint8_t norm() const override { return list_.postings_[pos_].norm; }

  bool block_info(DocId target, BlockInfo *out) const override {
    const auto &blocks = list_.blocks_;
    const auto it = std::lower_bound(
        blocks.begin(), blocks.end(), target,
        [](const BlockInfo &b, DocId t) { return b.last_doc < t; });
    if (it == blocks.end()) return false;
    *out = *it;
    return true;
  }

  uint32_t max_tf() const override { return list_.max_tf_; }
  uint8_t min_norm() const override { return list_.min_norm_; }

  bool positions(std::vector<uint32_t> *out) override {
    if (list_.positions_.empty()) return false;
    const std::vector<uint32_t> &p = list_.positions_[pos_];
    out->insert(out->end(), p.begin(), p.end());
    return true;
  }

 private:
  const MemoryPostings &list_;
  size_t pos_ = 0;
};

MemoryPostings::MemoryPostings(std::vector<Posting> postings,
                               size_t block_size)
    : postings_(std::move(postings)) {
  if (block_size == 0) throw std::invalid_argument("block size must be > 0");
  for (size_t i = 0; i < postings_.size(); i++) {
    const Posting &p = postings_[i];
    if (p.tf == 0) throw std::invalid_argument("posting with tf 0");
    if (p.doc == kNoMoreDocs) throw std::invalid_argument("reserved doc id");
    if (i > 0 && postings_[i - 1].doc >= p.doc) {
      throw std::invalid_argument("postings not sorted by doc");
    }
    max_tf_ = std::max(max_tf_, p.tf);
    min_norm_ = std::min(min_norm_, p.norm);
  }
  for (size_t start = 0; start < postings_.size(); start += block_size) {
    const size_t end = std::min(start + block_size, postings_.size());
    PostingCursor::BlockInfo block{postings_[end - 1].doc, 0, 255};
    for (size_t i = start; i < end; i++) {
      block.max_tf = std::max(block.max_tf, postings_[i].tf);
      block.min_norm = std::min(block.min_norm, postings_[i].norm);
    }
    blocks_.push_back(block);
  }
}

MemoryPostings::MemoryPostings(std::vector<Posting> postings,
                               std::vector<std::vector<uint32_t>> positions,
                               size_t block_size)
    : MemoryPostings(std::move(postings), block_size) {
  if (positions.size() != postings_.size()) {
    throw std::invalid_argument("positions differ from the postings");
  }
  for (size_t i = 0; i < positions.size(); i++) {
    const std::vector<uint32_t> &p = positions[i];
    if (p.size() != postings_[i].tf || !std::is_sorted(p.begin(), p.end())) {
      throw std::invalid_argument("positions do not match the tf");
    }
  }
  positions_ = std::move(positions);
}

std::unique_ptr<PostingCursor> MemoryPostings::cursor() const {
  return std::make_unique<MemoryPostingCursor>(*this);
}

}  // namespace vts::scoring

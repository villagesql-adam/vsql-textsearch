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

#include "analysis/token_filter.h"

#include <algorithm>

#include "vts_porter.h"

#include "analysis/unicode.h"
#include "analysis/utf8.h"

namespace vts::analysis {

bool PossessiveFilter::apply(std::string *term) const {
  const size_t n = term->size();
  if (n < 2) return true;
  const char last = (*term)[n - 1];
  if (last != 's' && last != 'S') return true;
  const std::string_view before(term->data(), n - 1);
  for (const std::string_view apostrophe :
       {std::string_view("'"), std::string_view("\xE2\x80\x99"),
        std::string_view("\xEF\xBC\x87")}) {
    if (before.ends_with(apostrophe)) {
      term->resize(n - 1 - apostrophe.size());
      return true;
    }
  }
  return true;
}

bool LowercaseFilter::apply(std::string *term) const {
  // Fast path: ASCII-only terms fold in place.
  bool ascii = true;
  for (char &c : *term) {
    const auto b = static_cast<unsigned char>(c);
    if (b >= 0x80) {
      ascii = false;
      break;
    }
    if (b >= 'A' && b <= 'Z') c = static_cast<char>(b + ('a' - 'A'));
  }
  if (ascii) return true;

  std::string folded;
  folded.reserve(term->size());
  size_t pos = 0;
  while (pos < term->size()) {
    append_utf8(fold_case(decode_utf8(*term, &pos)), &folded);
  }
  term->swap(folded);
  return true;
}

bool LengthFilter::apply(std::string *term) const {
  const size_t n = count_code_points(*term);
  return n >= min_ && n <= max_;
}

bool StopwordFilter::apply(std::string *term) const {
  return !list_->contains(*term);
}

bool SnowballFilter::apply(std::string *term) const {
  std::string stemmed;
  stemmer_.stem(*term, &stemmed);
  term->swap(stemmed);
  return !term->empty();
}

bool PorterCFilter::apply(std::string *term) const {
  // The C stemmer works on bytes. To stem by characters, as Lucene's Java
  // port does, each non-ASCII character becomes one placeholder byte that
  // the stemmer takes for a consonant (as it takes any non-vowel), the same
  // byte for the same character, and is put back afterwards. The stemmer
  // only rewrites ASCII suffixes, so the placeholders stay where they were.
  std::string bytes;
  std::vector<std::string_view> originals;  // by placeholder
  size_t chars = 0;
  for (size_t i = 0; i < term->size();) {
    const unsigned char lead = static_cast<unsigned char>((*term)[i]);
    size_t len = 1;
    if (lead >= 0xF0) {
      len = 4;
    } else if (lead >= 0xE0) {
      len = 3;
    } else if (lead >= 0xC0) {
      len = 2;
    }
    len = std::min(len, term->size() - i);
    chars++;
    if (len == 1) {
      bytes.push_back(static_cast<char>(lead));
    } else {
      const std::string_view cp(term->data() + i, len);
      auto it = std::find(originals.begin(), originals.end(), cp);
      if (it == originals.end()) {
        // Placeholders 0x80..0xFF: never a vowel, 'y' or a suffix letter.
        if (originals.size() == 128) return true;  // leave such terms alone
        originals.push_back(cp);
        it = originals.end() - 1;
      }
      bytes.push_back(static_cast<char>(0x80 + (it - originals.begin())));
    }
    i += len;
  }
  // Lucene leaves terms of one or two characters alone.
  if (chars <= 2) return true;

  struct Deleter {
    void operator()(stemmer *z) const { vts_porter_free_stemmer(z); }
  };
  thread_local std::unique_ptr<stemmer, Deleter> z(
      vts_porter_create_stemmer());
  if (z == nullptr) return true;
  const int last = vts_porter_stem(z.get(), bytes.data(),
                                   static_cast<int>(bytes.size()) - 1);
  std::string out;
  for (int i = 0; i <= last; i++) {
    const unsigned char b = static_cast<unsigned char>(bytes[i]);
    if (b < 0x80) {
      out.push_back(static_cast<char>(b));
    } else {
      out.append(originals[b - 0x80]);
    }
  }
  *term = std::move(out);
  return true;
}

}  // namespace vts::analysis

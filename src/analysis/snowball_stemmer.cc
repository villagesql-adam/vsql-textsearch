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

#include "analysis/snowball_stemmer.h"

#include <algorithm>
#include <array>
#include <climits>

#include "api.h"
#include "stem_UTF_8_arabic.h"
#include "stem_UTF_8_armenian.h"
#include "stem_UTF_8_basque.h"
#include "stem_UTF_8_catalan.h"
#include "stem_UTF_8_danish.h"
#include "stem_UTF_8_dutch.h"
#include "stem_UTF_8_dutch_porter.h"
#include "stem_UTF_8_english.h"
#include "stem_UTF_8_esperanto.h"
#include "stem_UTF_8_estonian.h"
#include "stem_UTF_8_finnish.h"
#include "stem_UTF_8_french.h"
#include "stem_UTF_8_german.h"
#include "stem_UTF_8_greek.h"
#include "stem_UTF_8_hindi.h"
#include "stem_UTF_8_hungarian.h"
#include "stem_UTF_8_indonesian.h"
#include "stem_UTF_8_irish.h"
#include "stem_UTF_8_italian.h"
#include "stem_UTF_8_lithuanian.h"
#include "stem_UTF_8_nepali.h"
#include "stem_UTF_8_norwegian.h"
#include "stem_UTF_8_polish.h"
#include "stem_UTF_8_porter.h"
#include "stem_UTF_8_portuguese.h"
#include "stem_UTF_8_romanian.h"
#include "stem_UTF_8_russian.h"
#include "stem_UTF_8_serbian.h"
#include "stem_UTF_8_spanish.h"
#include "stem_UTF_8_swedish.h"
#include "stem_UTF_8_tamil.h"
#include "stem_UTF_8_turkish.h"
#include "stem_UTF_8_yiddish.h"

namespace vts::analysis {

namespace {

struct Module {
  std::string_view name;
  SN_env *(*create)();
  void (*close)(SN_env *);
  int (*stem)(SN_env *);
};

#define VTS_SNOWBALL_MODULE(lang) \
  Module{#lang, lang##_UTF_8_create_env, lang##_UTF_8_close_env, \
         lang##_UTF_8_stem}

// Sorted by name.
constexpr std::array kModules = {
    VTS_SNOWBALL_MODULE(arabic),     VTS_SNOWBALL_MODULE(armenian),
    VTS_SNOWBALL_MODULE(basque),     VTS_SNOWBALL_MODULE(catalan),
    VTS_SNOWBALL_MODULE(danish),     VTS_SNOWBALL_MODULE(dutch),
    VTS_SNOWBALL_MODULE(dutch_porter), VTS_SNOWBALL_MODULE(english),
    VTS_SNOWBALL_MODULE(esperanto),  VTS_SNOWBALL_MODULE(estonian),
    VTS_SNOWBALL_MODULE(finnish),    VTS_SNOWBALL_MODULE(french),
    VTS_SNOWBALL_MODULE(german),     VTS_SNOWBALL_MODULE(greek),
    VTS_SNOWBALL_MODULE(hindi),      VTS_SNOWBALL_MODULE(hungarian),
    VTS_SNOWBALL_MODULE(indonesian), VTS_SNOWBALL_MODULE(irish),
    VTS_SNOWBALL_MODULE(italian),    VTS_SNOWBALL_MODULE(lithuanian),
    VTS_SNOWBALL_MODULE(nepali),     VTS_SNOWBALL_MODULE(norwegian),
    VTS_SNOWBALL_MODULE(polish),     VTS_SNOWBALL_MODULE(porter),
    VTS_SNOWBALL_MODULE(portuguese), VTS_SNOWBALL_MODULE(romanian),
    VTS_SNOWBALL_MODULE(russian),    VTS_SNOWBALL_MODULE(serbian),
    VTS_SNOWBALL_MODULE(spanish),    VTS_SNOWBALL_MODULE(swedish),
    VTS_SNOWBALL_MODULE(tamil),      VTS_SNOWBALL_MODULE(turkish),
    VTS_SNOWBALL_MODULE(yiddish),
};

#undef VTS_SNOWBALL_MODULE

// This thread's Snowball state, one per language, created on first use.
class ThreadStates {
 public:
  ThreadStates() { envs_.fill(nullptr); }
  ~ThreadStates() {
    for (size_t i = 0; i < envs_.size(); i++) {
      if (envs_[i] != nullptr) kModules[i].close(envs_[i]);
    }
  }
  ThreadStates(const ThreadStates &) = delete;
  ThreadStates &operator=(const ThreadStates &) = delete;

  SN_env *get(size_t index) {
    if (envs_[index] == nullptr) envs_[index] = kModules[index].create();
    return envs_[index];
  }

 private:
  std::array<SN_env *, kModules.size()> envs_;
};

ThreadStates &thread_states() {
  thread_local ThreadStates states;
  return states;
}

}  // namespace

const std::vector<SnowballStemmer> &SnowballStemmer::all() {
  static const std::vector<SnowballStemmer> stemmers = [] {
    std::vector<SnowballStemmer> v;
    for (size_t i = 0; i < kModules.size(); i++) v.push_back(SnowballStemmer(i));
    return v;
  }();
  return stemmers;
}

const SnowballStemmer *SnowballStemmer::find(std::string_view language) {
  const auto it = std::lower_bound(
      kModules.begin(), kModules.end(), language,
      [](const Module &m, std::string_view name) { return m.name < name; });
  if (it == kModules.end() || it->name != language) return nullptr;
  return &all()[static_cast<size_t>(it - kModules.begin())];
}

std::vector<std::string_view> SnowballStemmer::languages() {
  std::vector<std::string_view> names;
  for (const Module &m : kModules) names.push_back(m.name);
  return names;
}

std::string_view SnowballStemmer::language() const {
  return kModules[index_].name;
}

void SnowballStemmer::stem(std::string_view word, std::string *out) const {
  SN_env *env = thread_states().get(index_);
  if (env == nullptr || word.size() > static_cast<size_t>(INT_MAX) ||
      SN_set_current(env, static_cast<int>(word.size()),
                     reinterpret_cast<const symbol *>(word.data())) < 0 ||
      kModules[index_].stem(env) < 0) {
    out->assign(word);
    return;
  }
  out->assign(reinterpret_cast<const char *>(env->p),
              static_cast<size_t>(env->l));
}

}  // namespace vts::analysis

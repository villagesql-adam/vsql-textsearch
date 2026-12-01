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

// The entry point of the analysis layer: turns text into the terms an index
// stores and a query looks up. The index layer depends on this header only;
// how terms are produced (tokenizing, case folding, stopwords, stemming) is
// private to the analysis layer.

#ifndef VTS_ANALYSIS_ANALYZER_H
#define VTS_ANALYSIS_ANALYZER_H

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "analysis/analyzer_spec.h"
#include "analysis/token.h"

namespace vts::analysis {

class Tokenizer;
class TokenFilter;

// Terms longer than this (in bytes) are dropped, as PostgreSQL does.
inline constexpr size_t kMaxTermBytes = 2047;

class Analyzer {
 public:
  // Builds the analyzer for a built-in name ("english", "simple", ...) or a
  // canonical spec string ("my@1: unicode@1 | lowercase@1"). Returns nullptr
  // and sets *error if the name is unknown or a component is unknown, has an
  // unsupported version or invalid arguments.
  static std::unique_ptr<Analyzer> create(std::string_view name_or_spec,
                                          std::string *error);
  static std::unique_ptr<Analyzer> create(const AnalyzerSpec &spec,
                                          std::string *error);

  // The spec of a built-in analyzer, or std::nullopt.
  static std::optional<AnalyzerSpec> builtin_spec(std::string_view name);

  // Names of the built-in analyzers, sorted.
  static std::vector<std::string> builtin_names();

  ~Analyzer();

  // Calls out once per term, in order. Positions come from the tokenizer;
  // terms dropped by a filter or for length leave a gap. Safe to call from
  // several threads at once.
  void analyze(std::string_view utf8, TokenSink out) const;

  const AnalyzerSpec &spec() const { return spec_; }

 private:
  Analyzer(AnalyzerSpec spec, std::unique_ptr<Tokenizer> tokenizer,
           std::vector<std::unique_ptr<TokenFilter>> filters);

  AnalyzerSpec spec_;
  std::unique_ptr<Tokenizer> tokenizer_;
  std::vector<std::unique_ptr<TokenFilter>> filters_;
};

}  // namespace vts::analysis

#endif  // VTS_ANALYSIS_ANALYZER_H

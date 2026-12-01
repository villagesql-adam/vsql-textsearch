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

#include "analysis/analyzer_spec.h"

#include <charconv>
#include <limits>

namespace vts::analysis {

namespace {

bool is_name_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

bool is_arg_char(char c) {
  return is_name_char(c) || (c >= 'A' && c <= 'Z') || c == '.' || c == '-';
}

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
    s.remove_suffix(1);
  }
  return s;
}

bool fail(std::string *error, std::string message) {
  if (error != nullptr) *error = std::move(message);
  return false;
}

// Parses "name@version" into *name and *version.
bool parse_name_version(std::string_view s, std::string *name,
                        uint32_t *version, std::string *error) {
  s = trim(s);
  const size_t at = s.find('@');
  if (at == std::string_view::npos) {
    return fail(error, "missing '@version' in '" + std::string(s) + "'");
  }
  const std::string_view n = trim(s.substr(0, at));
  const std::string_view v = trim(s.substr(at + 1));
  if (n.empty()) return fail(error, "empty name in '" + std::string(s) + "'");
  for (char c : n) {
    if (!is_name_char(c)) {
      return fail(error, "invalid character in name '" + std::string(n) + "'");
    }
  }
  uint32_t value = 0;
  const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), value);
  if (v.empty() || ec != std::errc() || ptr != v.data() + v.size() ||
      value == 0) {
    return fail(error, "invalid version '" + std::string(v) + "' of '" +
                           std::string(n) + "'");
  }
  *name = std::string(n);
  *version = value;
  return true;
}

bool parse_component(std::string_view s, ComponentSpec *out,
                     std::string *error) {
  s = trim(s);
  std::string_view head = s;
  std::string_view arg_list;
  const size_t open = s.find('(');
  if (open != std::string_view::npos) {
    if (s.back() != ')') {
      return fail(error, "missing ')' in '" + std::string(s) + "'");
    }
    head = s.substr(0, open);
    arg_list = s.substr(open + 1, s.size() - open - 2);
  } else if (s.find(')') != std::string_view::npos) {
    return fail(error, "unexpected ')' in '" + std::string(s) + "'");
  }
  if (!parse_name_version(head, &out->name, &out->version, error)) {
    return false;
  }
  out->args.clear();
  if (open == std::string_view::npos) return true;

  while (true) {
    const size_t comma = arg_list.find(',');
    const std::string_view arg = trim(arg_list.substr(0, comma));
    if (arg.empty()) {
      return fail(error, "empty argument in '" + std::string(s) + "'");
    }
    for (char c : arg) {
      if (!is_arg_char(c)) {
        return fail(error,
                    "invalid character in argument '" + std::string(arg) + "'");
      }
    }
    out->args.emplace_back(arg);
    if (comma == std::string_view::npos) break;
    arg_list.remove_prefix(comma + 1);
  }
  return true;
}

}  // namespace

std::string ComponentSpec::to_string() const {
  std::string s = name + "@" + std::to_string(version);
  if (!args.empty()) {
    s += '(';
    for (size_t i = 0; i < args.size(); i++) {
      if (i > 0) s += ',';
      s += args[i];
    }
    s += ')';
  }
  return s;
}

std::string AnalyzerSpec::to_string() const {
  std::string s = name + "@" + std::to_string(version) + ": " +
                  tokenizer.to_string();
  for (const ComponentSpec &f : filters) s += " | " + f.to_string();
  return s;
}

std::optional<AnalyzerSpec> AnalyzerSpec::parse(std::string_view text,
                                                std::string *error) {
  AnalyzerSpec spec;
  const size_t colon = text.find(':');
  if (colon == std::string_view::npos) {
    fail(error, "missing ':' after the analyzer name");
    return std::nullopt;
  }
  if (!parse_name_version(text.substr(0, colon), &spec.name, &spec.version,
                          error)) {
    return std::nullopt;
  }

  std::string_view body = text.substr(colon + 1);
  bool first = true;
  while (true) {
    const size_t bar = body.find('|');
    ComponentSpec component;
    if (!parse_component(body.substr(0, bar), &component, error)) {
      return std::nullopt;
    }
    if (first) {
      spec.tokenizer = std::move(component);
      first = false;
    } else {
      spec.filters.push_back(std::move(component));
    }
    if (bar == std::string_view::npos) break;
    body.remove_prefix(bar + 1);
  }
  return spec;
}

}  // namespace vts::analysis

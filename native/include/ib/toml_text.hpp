// SPDX-License-Identifier: MIT
#pragma once
// The small TOML subset of the project's own files: [section] headers and key = value lines with strings, integers
// and booleans. Anything else in a file is ignored, so an old program opens a newer file.
#include <map>
#include <string>
#include <string_view>

namespace ib::native {

// "section/key" (or "key" before the first section) -> raw value, strings without their quotes.
std::map<std::string, std::string> readToml(const std::string& text);

// The same text with one value changed: every other line, comments included, stays as it was. A missing key goes
// under its section, and a missing section at the end. `raw`: as written in the file (a string with its quotes).
std::string withTomlValue(const std::string& text, std::string_view section, std::string_view key, std::string_view raw);

} // namespace ib::native

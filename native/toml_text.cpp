// SPDX-License-Identifier: MIT
#include "ib/toml_text.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <vector>

namespace ib::native {
namespace {

std::string trim(std::string s) {
    const auto keep = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), keep));
    s.erase(std::find_if(s.rbegin(), s.rend(), keep).base(), s.end());
    return s;
}

// One line without its comment and the spaces around it.
std::string content(std::string line) {
    bool quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') quoted = !quoted;
        else if (line[i] == '#' && !quoted) { line.resize(i); break; }
    }
    return trim(std::move(line));
}

bool header(const std::string& line, std::string& section) {
    if (line.size() < 2 || line.front() != '[' || line.back() != ']') return false;
    section = trim(line.substr(1, line.size() - 2));
    return true;
}

} // namespace

std::map<std::string, std::string> readToml(const std::string& text) {
    std::map<std::string, std::string> values;
    std::istringstream in(text);
    std::string line, section;
    while (std::getline(in, line)) {
        line = content(std::move(line));
        if (line.empty() || header(line, section)) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
        values[section.empty() ? key : section + "/" + key] = value;
    }
    return values;
}

std::string withTomlValue(const std::string& text, std::string_view section, std::string_view key, std::string_view raw) {
    const std::string end = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const std::string row = std::string(key) + " = " + std::string(raw);
    std::vector<std::string> lines;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    std::string now;
    size_t under = section.empty() ? 0 : std::string::npos; // where a new key goes
    bool written = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string line = content(lines[i]);
        if (header(line, now)) {
            if (now == section) under = i + 1;
            continue;
        }
        const size_t eq = line.find('=');
        // Every repetition: the last one is the value that is read.
        if (now == section && eq != std::string::npos && trim(line.substr(0, eq)) == key) { lines[i] = row; written = true; }
    }
    if (!written && under != std::string::npos) lines.insert(lines.begin() + std::ptrdiff_t(under), row);
    else if (!written) {
        if (!lines.empty() && !lines.back().empty()) lines.emplace_back();
        lines.push_back("[" + std::string(section) + "]");
        lines.push_back(row);
    }
    std::string out;
    for (const auto& line : lines) out += line + end;
    return out;
}

} // namespace ib::native

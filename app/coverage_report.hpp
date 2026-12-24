// SPDX-License-Identifier: MIT
#pragma once
// What a campaign went through (IB16.2), for people: a few lines for the
// report and the whole list, with everything that no session has seen. One
// kept file for each session, so a session that was already checked does not
// have to be played again only for this.
//
//   ILLBLEED-COBERTURA 1
//   gravacao SHA256     recording that was played
//   programa SHA256     program that played it
//   ...                 boot::Coverage::text()
//   soma CRC32          of everything above, 8 hexadecimal digits
#include "system/machine/coverage.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ib::app {

struct CoverageKey { std::string recording, program; };
// Throws when it cannot be written; the file that was there stays whole.
void writeCoverage(const std::filesystem::path& file, const CoverageKey& key, const boot::Coverage& c);
// Nothing when there is no file, when it is not whole or when it is of another recording or program.
std::optional<boot::Coverage> readCoverage(const std::filesystem::path& file, const CoverageKey& key);

// "final A" or "final B", as the disc names them.
std::string endingName(const boot::Coverage::End& end);
std::vector<std::string> coverageSummary(const boot::Coverage& c);
std::string coverageList(const boot::Coverage& c);

} // namespace ib::app

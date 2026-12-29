// SPDX-License-Identifier: MIT
#pragma once
// One answer over HTTPS, with WinHTTP: Windows checks the server's certificate, the system's proxy is used, and a
// redirect is followed only to another HTTPS address. Used by the Builder's downloads and by the search for a new
// version.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace ib::native {

struct HttpsLimits {
    uint64_t bytes = 0;                          // a longer answer is refused
    int connectMs = 15000, answerMs = 30000;     // for each step: address and connection; request and each read
};

// Asks for `url` (https:// only) and gives the answer to `write` piece by piece. `program` is all the server is told
// about who asks. `cancelled` is asked between two reads and may be empty. Throws std::runtime_error with the cause
// for the user (address not found, no connection, time-out, certificate, proxy, HTTP status, incomplete answer).
void httpsGet(const std::string& url, const std::wstring& program, const HttpsLimits& limits,
              const std::function<void(const char*, size_t)>& write, const std::function<bool()>& cancelled = {});

} // namespace ib::native

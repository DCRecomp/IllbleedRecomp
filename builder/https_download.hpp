// SPDX-License-Identifier: MIT
#pragma once
// One file over HTTPS, with WinHTTP: Windows checks the server's certificate, the system's proxy is used, and a
// redirect is followed only to another HTTPS address.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace ib::builder {

// Downloads `url` (https:// only) to `file`, which it creates or replaces. A server that sends more than `size`
// bytes is refused. `cancelled` is asked between two reads and `progress` gets the bytes received so far; both may
// be empty. Throws std::runtime_error with the cause for the user (address not found, no connection, time-out,
// certificate, proxy, HTTP status, incomplete file, disk) and leaves no `file` behind.
void downloadHttps(const std::string& url, const std::filesystem::path& file, uint64_t size,
                   const std::function<bool()>& cancelled = {}, const std::function<void(uint64_t)>& progress = {});

} // namespace ib::builder

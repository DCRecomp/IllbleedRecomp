// SPDX-License-Identifier: MIT
#include "https_download.hpp"

#include <windows.h>
#include <winhttp.h>

#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace ib::builder {
namespace fs = std::filesystem;
namespace {

struct CloseInternet {
    void operator()(void* handle) const { WinHttpCloseHandle(handle); }
};
using Internet = std::unique_ptr<void, CloseInternet>;

std::string reason(DWORD error) {
    switch (error) {
    case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "the server's address was not found; check the internet connection";
    case ERROR_WINHTTP_CANNOT_CONNECT: return "no connection to the server; check the internet connection, the proxy or the firewall";
    case ERROR_WINHTTP_CONNECTION_ERROR: return "the connection was interrupted";
    case ERROR_WINHTTP_TIMEOUT: return "the server took too long to answer";
    case ERROR_WINHTTP_SECURE_FAILURE:
        return "Windows refused the server's certificate or its type of secure connection; check the date of this PC, and any program or proxy that inspects secure connections";
    case ERROR_WINHTTP_CLIENT_AUTH_CERT_NEEDED: return "the server or the proxy asks for a certificate of this PC";
    case ERROR_WINHTTP_REDIRECT_FAILED: return "too many redirects";
    default: return "Windows network error " + std::to_string(error);
    }
}

[[noreturn]] void fail(DWORD error) { throw std::runtime_error(reason(error)); }

DWORD numberHeader(HINTERNET request, DWORD which, DWORD missing) {
    DWORD value = 0, size = sizeof value;
    return WinHttpQueryHeaders(request, which | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &value, &size, WINHTTP_NO_HEADER_INDEX)
               ? value
               : missing;
}

void receive(const std::wstring& url, std::ofstream& out, uint64_t size, const std::function<bool()>& cancelled,
             const std::function<void(uint64_t)>& progress) {
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), DWORD(url.size()), 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS)
        throw std::runtime_error("only https:// addresses are accepted");
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    const std::wstring path = std::wstring(parts.lpszUrlPath, parts.dwUrlPathLength) + std::wstring(parts.lpszExtraInfo, parts.dwExtraInfoLength);

    const Internet session(WinHttpOpen(L"Illbleed-Recompiler", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) fail(GetLastError());
    WinHttpSetTimeouts(session.get(), 15000, 15000, 30000, 30000);
    // TLS 1.2 or newer; Windows 10 has no TLS 1.3 here.
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    if (!WinHttpSetOption(session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) {
        protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        if (!WinHttpSetOption(session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof protocols)) fail(GetLastError());
    }
    const Internet connection(WinHttpConnect(session.get(), host.c_str(), parts.nPort, 0));
    if (!connection) fail(GetLastError());
    const Internet request(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE));
    if (!request) fail(GetLastError());
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    if (!WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof redirects)) fail(GetLastError());
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
        fail(GetLastError());

    const DWORD status = numberHeader(request.get(), WINHTTP_QUERY_STATUS_CODE, 0);
    if (status == HTTP_STATUS_PROXY_AUTH_REQ) throw std::runtime_error("the network's proxy asks for a user name and password");
    if (status != HTTP_STATUS_OK) throw std::runtime_error("the server answered with HTTP status " + std::to_string(status));
    const DWORD announced = numberHeader(request.get(), WINHTTP_QUERY_CONTENT_LENGTH, 0);

    std::vector<char> buffer(256 * 1024);
    uint64_t received = 0;
    for (;;) {
        if (cancelled && cancelled()) throw std::runtime_error("cancelled");
        DWORD got = 0;
        if (!WinHttpReadData(request.get(), buffer.data(), DWORD(buffer.size()), &got)) fail(GetLastError());
        if (!got) break;
        received += got;
        if (received > size) throw std::runtime_error("the server sent a larger file than the published one");
        out.write(buffer.data(), std::streamsize(got));
        if (!out) throw std::runtime_error("the file could not be written; check the free space on the disk");
        if (progress) progress(received);
    }
    if (announced && received != announced) throw std::runtime_error("the download stopped before the end");
}

} // namespace

void downloadHttps(const std::string& url, const fs::path& file, uint64_t size, const std::function<bool()>& cancelled,
                   const std::function<void(uint64_t)>& progress) {
    try {
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("the file could not be created");
        receive(std::wstring(url.begin(), url.end()), out, size, cancelled, progress);
        out.close();
        if (!out) throw std::runtime_error("the file could not be written; check the free space on the disk");
    } catch (...) {
        std::error_code ignored;
        fs::remove(file, ignored);
        throw;
    }
}

} // namespace ib::builder

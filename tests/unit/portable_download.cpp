// SPDX-License-Identifier: MIT
// The download of the portable compiler: what is refused, what stays on the disk and what the player reads.
// Without arguments beyond the folder it uses no internet. "--online" (by hand) downloads the real pieces and
// visits public test servers with bad certificates.
#include "https_download.hpp"
#include "portable_compiler.hpp"

#include <winsock2.h>
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using ib::builder::downloadHttps;
using ib::builder::portable::fetch;
using ib::builder::portable::kPieces;
using ib::builder::portable::Piece;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "FAIL: " << what << '\n';
    ++failures;
}
bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

void write(const fs::path& file, const std::string& bytes) { std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes; }

// The message of the error `action` throws, or "" when it throws none.
template <class Action> std::string errorOf(Action action) {
    try {
        action();
    } catch (const std::exception& e) {
        return e.what();
    }
    return {};
}

// A port of this PC. With `listening`, a server that hangs up on whoever connects; else a port nobody answers.
struct Port {
    SOCKET socket = INVALID_SOCKET;
    int number = 0;
    std::thread server;
    explicit Port(bool listening) {
        socket = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof address;
        if (bind(socket, reinterpret_cast<sockaddr*>(&address), size) || getsockname(socket, reinterpret_cast<sockaddr*>(&address), &size) ||
            (listening && listen(socket, 1)))
            throw std::runtime_error("no local port for the test");
        number = ntohs(address.sin_port);
        if (listening)
            server = std::thread([this] {
                for (SOCKET client; (client = accept(socket, nullptr, nullptr)) != INVALID_SOCKET;) closesocket(client);
            });
    }
    ~Port() {
        closesocket(socket);
        if (server.joinable()) server.join();
    }
};

void offline(const fs::path& dir) {
    const fs::path file = dir / "file.bin";
    for (const char* url : {"http://localhost/file", "ftp://localhost/file", "file:///C:/Windows/win.ini", "localhost", ""}) {
        write(file, "old");
        const std::string error = errorOf([&] { downloadHttps(url, file, 100); });
        check(has(error, "only https://"), std::string("only HTTPS is accepted: ") + url + " -> " + error);
        check(!fs::exists(file), std::string("nothing is left behind: ") + url);
    }
    std::string error = errorOf([&] { downloadHttps("https://illbleed-recompiler.invalid/file", file, 100); });
    check(has(error, "address was not found") || has(error, "no connection"), "a server that does not exist: " + error);
    check(!fs::exists(file), "nothing is left behind by a server that does not exist");
    {
        const Port closed(false);
        error = errorOf([&] { downloadHttps("https://127.0.0.1:" + std::to_string(closed.number) + "/file", file, 100); });
        check(has(error, "no connection to the server"), "a port nobody answers: " + error);
        check(!fs::exists(file), "nothing is left behind by a closed port");
    }
    {
        const Port rude(true);
        error = errorOf([&] { downloadHttps("https://127.0.0.1:" + std::to_string(rude.number) + "/file", file, 100); });
        check(!error.empty(), "a server that hangs up is an error");
        check(!fs::exists(file), "nothing is left behind by a server that hangs up");
        std::cout << "server that hangs up: " << error << '\n';
    }
    error = errorOf([&] { downloadHttps("https://localhost/file", dir / "no folder" / "file.bin", 100); });
    check(has(error, "could not be created"), "a folder that does not exist: " + error);

    // SHA-256 of "good".
    const Piece piece{"Piece", "piece.zip", "https://localhost/piece.zip", "770e607624d689265ca6c44884d0807d9b054d23c473c106c72be9de08b7376c", 4, "none"};
    const fs::path kept = dir / "piece.zip", part = dir / "piece.zip.part";
    int calls = 0;
    std::vector<std::string> lines;
    const auto log = [&](const std::string& line) { lines.push_back(line); };
    const auto get = [&](const std::string& bytes) {
        return [&calls, &part, bytes](const Piece&, const fs::path& to) {
            ++calls;
            check(to == part, "the download goes to the .part file");
            check(!fs::exists(to), "an old .part file is removed first");
            write(to, bytes);
        };
    };
    write(part, "half of an older download");
    error = errorOf([&] { fetch(piece, dir, log, get("bad!")); });
    check(has(error, "Piece does not match its published SHA-256"), "wrong bytes are refused: " + error);
    check(!fs::exists(kept) && !fs::exists(part), "wrong bytes leave no file");
    error = errorOf([&] {
        fetch(piece, dir, log, [](const Piece&, const fs::path&) { throw std::runtime_error("the server took too long to answer"); });
    });
    check(error == "download failed: Piece (the server took too long to answer)", "the cause reaches the player: " + error);
    check(!fs::exists(kept), "a failed download leaves no file");
    calls = 0;
    write(kept, "changed on the disk");
    error = errorOf([&] { fetch(piece, dir, log, get("good")); });
    check(error.empty() && calls == 1 && fs::exists(kept) && !fs::exists(part), "a changed file is downloaded again: " + error);
    lines.clear();
    error = errorOf([&] { fetch(piece, dir, log, get("bad!")); });
    check(error.empty() && calls == 1 && lines.empty(), "a good file is used again without a download: " + error);
    for (const Piece& real : kPieces) check(std::string(real.url).starts_with("https://"), std::string("HTTPS address: ") + real.name);
}

void online(const fs::path& dir) {
    const fs::path file = dir / "online.bin";
    const auto report = [&](const char* what, const std::string& url, uint64_t size, const std::string& expected) {
        const std::string error = errorOf([&] { downloadHttps(url, file, size); });
        std::cout << what << ": " << (error.empty() ? "downloaded" : error) << '\n';
        check(expected.empty() ? error.empty() : has(error, expected), std::string(what) + ": " + error);
        check(fs::exists(file) == expected.empty(), std::string(what) + ": file on the disk");
    };
    report("expired certificate", "https://expired.badssl.com/", 1 << 20, "Windows refused the server's certificate");
    report("certificate of another name", "https://wrong.host.badssl.com/", 1 << 20, "Windows refused the server's certificate");
    report("self-signed certificate", "https://self-signed.badssl.com/", 1 << 20, "Windows refused the server's certificate");
    report("unknown authority", "https://untrusted-root.badssl.com/", 1 << 20, "Windows refused the server's certificate");
    report("TLS 1.0 only", "https://tls-v1-0.badssl.com:1010/", 1 << 20, "its type of secure connection");
    report("good certificate", "https://badssl.com/", 1 << 20, "");
    report("missing file", "https://github.com/ninja-build/ninja/releases/download/v1.12.1/none.zip", 1 << 20, "HTTP status 404");
    const Piece& ninja = kPieces[2];
    report("larger than published", ninja.url, ninja.bytes - 1, "larger file");
    report("redirected by GitHub", ninja.url, ninja.bytes, "");
    int asked = 0;
    const std::string error = errorOf([&] { downloadHttps(kPieces[0].url, file, kPieces[0].bytes, [&] { return ++asked > 3; }); });
    std::cout << "cancelled in the middle: " << error << '\n';
    check(error == "cancelled" && !fs::exists(file), "cancelling stops the download: " + error);
    Piece wrong = ninja;
    wrong.sha256 = kPieces[0].sha256;
    const auto get = [](const Piece& p, const fs::path& to) { downloadHttps(p.url, to, p.bytes); };
    const auto log = [](const std::string& line) { std::cout << line << '\n'; };
    const std::string refused = errorOf([&] { fetch(wrong, dir, log, get); });
    std::cout << "real file, wrong SHA-256: " << refused << '\n';
    check(has(refused, "does not match") && !fs::exists(dir / ninja.file), "a real file with another SHA-256 is refused: " + refused);
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const fs::path dir = fs::path(argv[1]);
    fs::remove_all(dir);
    fs::create_directories(dir);
    WSADATA sockets;
    if (WSAStartup(MAKEWORD(2, 2), &sockets)) return 2;
    if (argc > 2 && std::string(argv[2]) == "--online") online(dir);
    else offline(dir);
    WSACleanup();
    if (!failures) std::cout << "portable download ok\n";
    return failures ? 1 : 0;
}

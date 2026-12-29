// SPDX-License-Identifier: MIT
// The version in the main menu: which of two versions is newer, the Builder beside the game, the list of releases,
// the texts, the search without internet and the sign of the main menu. Nothing here uses the internet.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#endif
#include "ib/version_notice.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace ib::native;
namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

void order() {
    const char* const rising[] = {"0.9.7", "0.9.7-9", "0.9.7-16", "0.9.7-18", "0.9.10", "0.14.6", "0.15.0", "v0.15.3", "0.15.10", "0.16", "1.0.0", "1.0.0.1"};
    for (size_t a = 0; a < std::size(rising); ++a)
        for (size_t b = 0; b < std::size(rising); ++b)
            check(isNewer(rising[b], rising[a]) == (b > a), std::string(rising[b]) + " against " + rising[a]);
    check(!isNewer("v0.15.3", "0.15.3") && !isNewer("0.15.3", "v0.15.3") && !isNewer("0.15.0", "0.15"), "the same version");
    for (const char* text : {"", "v", "15", "0.", ".15", "0.15.", "0.15.3-", "0.15.3-beta", "0.15.3b", " 0.15.3", "0.15.3 ", "a.b", "-1.2", "0.-1", "1.2.3.4.5",
                             "0.99999999999", "latest"})
        check(!parseVersion(text) && !isNewer(text, "0.0.1") && !isNewer("99.0.0", text), std::string("not a version: \"") + text + '"');
}

void texts() {
    const auto pt = [](const char* builder, const char* online, bool launcher) { return versionWarning("0.15.3", builder, online, launcher, true); };
    check(pt("0.15.4", "", false) == L"Versão 0.15.4 baixada, mas o jogo ainda é a 0.15.3.\nGere o jogo de novo pelo Builder.", "a newer Builder");
    check(pt("0.15.4", "", true) == L"Versão 0.15.4 baixada, mas o jogo ainda é a 0.15.3.\nGere o jogo de novo pelo launcher, com a imagem do disco configurada.",
          "a newer Builder, in the launcher");
    check(pt("0.15.4", "v0.15.5", false) == pt("0.15.4", "", false), "both: only the Builder");
    check(pt("0.15.3", "v0.15.4", false) == L"Há uma versão nova: 0.15.4. Esta é a 0.15.3.\ngithub.com/DCRecomp/IllbleedRecomp/releases", "a newer release");
    for (const char* other : {"", "0.15.3", "v0.15.3", "0.15.2", "0.9.99", "?"})
        check(pt(other, other, false).empty() && pt(other, other, true).empty(), std::string("no warning for \"") + other + '"');
    check(versionWarning("?", "0.15.4", "v0.15.4", false, true).empty(), "no warning when the game's own version cannot be read");
    check(versionWarning("0.15.3", "0.15.4", "", false, false) == L"Version 0.15.4 was downloaded, but the game is still 0.15.3.\nBuild the game again with the Builder.", "English");
    check(versionWarning("0.15.3", "0.15.4", "", true, false).find(L"disc image") != std::wstring::npos, "English, in the launcher");
    check(versionWarning("0.15.3", "", "v0.16.0", false, false).find(L"new version: 0.16.0. This is 0.15.3.") != std::wstring::npos, "English, a newer release");
}

void releases() {
    const auto one = [](const std::string& tag, const char* draft, const std::string& more = "") {
        return "{\"url\": \"x\", \"author\": {\"login\": \"a\", \"tag_name\": \"v9.0.0\", \"draft\": false}, \"tag_name\": \"" + tag + "\", \"draft\": " + draft +
               ", \"prerelease\": true, \"assets\": [{\"name\": \"b\", \"tag_name\": \"v8.0.0\", \"draft\": false}], \"body\": \"" + more + "\"}";
    };
    check(newestRelease("[" + one("v0.15.3", "false") + "," + one("v0.15.10", "false") + ",\n" + one("v0.15.9", "false") + "]") == "v0.15.10", "by number, in any order");
    check(newestRelease("[" + one("v0.16.0", "true") + "," + one("v0.15.3", "false") + "]") == "v0.15.3", "drafts do not count");
    check(newestRelease("[" + one("nightly", "false") + "," + one("v0.15.3", "false") + "]") == "v0.15.3", "a tag that is not a version does not count");
    check(newestRelease("[" + one("v0.15.3", "false", "say \\\"tag_name\\\": \\\"v7.0.0\\\" }] \\\\") + "]") == "v0.15.3", "the text of a release is only text");
    check(newestRelease("[{\"draft\":false,\"tag_name\":\"v0.15.4\"}]") == "v0.15.4", "the keys in another order");
    const std::string whole = "[" + one("v0.15.3", "false") + "]";
    for (size_t n = 0; n < whole.size(); ++n) check(newestRelease(whole.substr(0, n)).empty(), "cut at " + std::to_string(n));
    for (const char* text : {"", "[]", "{}", "null", "<html></html>", "{\"message\": \"API rate limit exceeded\"}", "[{]}", "[}", "[] []", "\"", "]"})
        check(newestRelease(text).empty(), std::string("not a list of releases: ") + text);
}

void menuSign() {
    std::vector<uint8_t> ram(0x1000000);
    for (int state = 0; state < 10; ++state) {
        ram[0x1a5c30] = uint8_t(state);
        const auto before = ram;
        check(mainMenuIn(ram) == (state == 3 || state == 4) && ram == before, "state " + std::to_string(state) + " of the title");
    }
    ram[0x1a5c30] = 4;
    ram[0x1a5c33] = 1;
    check(!mainMenuIn(ram), "the whole word counts");
    check(!mainMenuIn({}) && !mainMenuIn(std::vector<uint8_t>(0x800000, 3)), "another size of memory");
}

#ifdef _WIN32
// The version resource of a program: a tree of blocks, each with its size, the size of its value, its kind and its name.
struct Block {
    std::wstring key, text;
    std::vector<Block> inside;
    std::vector<uint8_t> bytes() const {
        std::vector<uint8_t> out(6);
        const auto word = [&out](size_t at, size_t v) { out[at] = uint8_t(v); out[at + 1] = uint8_t(v >> 8); };
        const auto wide = [&out](const std::wstring& s) { for (size_t i = 0; i <= s.size(); ++i) { const wchar_t c = s.c_str()[i]; out.push_back(uint8_t(c)); out.push_back(uint8_t(c >> 8)); } };
        const auto align = [&out] { while (out.size() % 4) out.push_back(0); };
        wide(key);
        align();
        word(2, text.empty() ? 0 : text.size() + 1);
        word(4, 1);
        if (!text.empty()) wide(text);
        if (key == L"VS_VERSION_INFO") { // the fixed part, only with its signature and version
            word(2, 52);
            word(4, 0);
            for (const uint8_t b : {0xbd, 0x04, 0xef, 0xfe, 0, 0, 1, 0}) out.push_back(b);
            out.resize(out.size() + 44);
        }
        for (const auto& b : inside) { align(); const auto more = b.bytes(); out.insert(out.end(), more.begin(), more.end()); }
        word(0, out.size());
        return out;
    }
};
void program(const fs::path& file, const std::wstring& product, const std::wstring& version) {
    fs::create_directories(file.parent_path());
    wchar_t self[1024];
    GetModuleFileNameW(nullptr, self, 1024);
    fs::copy_file(self, file, fs::copy_options::overwrite_existing);
    auto data = Block{L"VS_VERSION_INFO", L"", {{L"StringFileInfo", L"", {{L"040904B0", L"", {{L"ProductName", product, {}}, {L"ProductVersion", version, {}}}}}}}}.bytes();
    const HANDLE update = BeginUpdateResourceW(file.c_str(), TRUE);
    if (!update || !UpdateResourceW(update, MAKEINTRESOURCEW(16), MAKEINTRESOURCEW(1), MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), data.data(), DWORD(data.size())) ||
        !EndUpdateResourceW(update, FALSE))
        throw std::runtime_error("the test program was not written");
}

void builders(const fs::path& dir, const fs::path& real) {
    fs::remove_all(dir);
    const std::wstring ours = L"Illbleed Recompiled";
    // As RecompLauncher installs it: the Builder, and the game in jogo\Illbleed.
    const fs::path install = dir / L"instalação", game = install / L"jogo" / L"Illbleed";
    fs::create_directories(game);
    check(builderVersionNear(game).empty(), "no Builder");
    program(install / L"ib-builder.exe", ours, L"0.15.4");
    check(builderVersionNear(game) == "0.15.4", "the Builder two folders above");
    // The whole tree on another place, as when it is copied to another PC.
    fs::rename(install, dir / L"copia");
    check(builderVersionNear(dir / L"copia" / L"jogo" / L"Illbleed") == "0.15.4", "no path is kept");
    fs::rename(dir / L"copia", install);
    program(install / L"jogo" / L"Illbleed-Recompiler.exe", ours, L"0.15.10");
    check(builderVersionNear(game) == "0.15.10", "the newest of two");
    program(game / L"ib-builder.exe", L"Another game", L"9.0.0");
    check(builderVersionNear(game) == "0.15.10", "a program of another product does not count");
    program(game / L"ib-builder.exe", ours, L"unknown");
    check(builderVersionNear(game) == "0.15.10", "nor a version that cannot be read");
    std::ofstream(game / L"ib-builder.exe", std::ios::trunc) << "not a program";
    check(builderVersionNear(game) == "0.15.10", "nor a broken file");
    fs::create_directories(game / L"a" / L"b" / L"c");
    check(builderVersionNear(game / L"a" / L"b" / L"c").empty(), "nor one farther away");
    builderVersionNear(L"C:\\"); // the root of a disk ends the search
    // The Builder of this very build says the version the game is compiled with.
    fs::create_directories(dir / "real");
    fs::copy_file(real, dir / "real" / "ib-builder.exe", fs::copy_options::overwrite_existing);
    const auto found = builderVersionNear(dir / "real");
    check(found == IB_VERSION_TEXT && versionWarning(IB_VERSION_TEXT, found, "", true, true).empty(), "the Builder of this build is not a newer one: " + found);
}

void launcher() {
    for (const auto& [value, inside] : {std::pair{L"1", true}, std::pair{L"0", false}, std::pair{L"yes, another text", true}, std::pair{static_cast<const wchar_t*>(nullptr), false}}) {
        SetEnvironmentVariableW(L"RECOMPLAUNCHER", value);
        check(insideLauncher() == inside, "RECOMPLAUNCHER");
    }
}

// Nobody answers, or a server takes the connection and says nothing: no version, within the limit, and the game is never held.
void offline() {
    using Clock = std::chrono::steady_clock;
    const auto address = [](SOCKET s) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof a;
        if (bind(s, reinterpret_cast<sockaddr*>(&a), size) || getsockname(s, reinterpret_cast<sockaddr*>(&a), &size)) throw std::runtime_error("no local port");
        return "https://127.0.0.1:" + std::to_string(ntohs(a.sin_port)) + "/releases";
    };
    const SOCKET closed = socket(AF_INET, SOCK_STREAM, 0), silent = socket(AF_INET, SOCK_STREAM, 0);
    const std::string urls[] = {address(closed), address(silent), "https://nobody.invalid/releases", "http://127.0.0.1/releases"};
    listen(silent, 1);
    OnlineVersion searches[std::size(urls)];
    for (size_t i = 0; i < std::size(urls); ++i) {
        const auto before = Clock::now();
        check(!searches[i].started() && searches[i].newest().empty(), "nothing before the start");
        searches[i].start(urls[i]);
        const auto took = Clock::now() - before;
        check(searches[i].started() && took < std::chrono::milliseconds(100), "the start does not wait: " + urls[i]);
    }
    const auto begin = Clock::now();
    for (size_t i = 0; i < std::size(urls); ++i) {
        while (!searches[i].finished() && Clock::now() - begin < std::chrono::seconds(30)) {
            check(searches[i].newest().empty(), "no version while it waits");
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        const double seconds = std::chrono::duration<double>(Clock::now() - begin).count();
        std::cout << urls[i] << ": " << seconds << " s\n";
        check(searches[i].finished() && searches[i].newest().empty() && seconds < 15, "ends without a version: " + urls[i]);
    }
    closesocket(closed);
    closesocket(silent);
}
#endif
} // namespace

int main(int argc, char** argv) {
    try {
#ifdef _WIN32
        if (argc == 3 && std::string(argv[1]) == "--online") { // by hand: the real list
            OnlineVersion v;
            v.start(argv[2]);
            while (!v.finished()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
            std::cout << "newest: " << v.newest() << '\n';
            return v.newest().empty();
        }
        if (argc != 3) return 2;
        WSADATA sockets;
        if (WSAStartup(MAKEWORD(2, 2), &sockets)) return 2;
        builders(argv[1], argv[2]);
        launcher();
        offline();
#else
        (void)argc, (void)argv;
#endif
        order();
        texts();
        releases();
        menuSign();
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    if (!failures) std::cout << "version notice ok\n";
    return failures ? 1 : 0;
}

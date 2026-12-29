// SPDX-License-Identifier: MIT
#include "install_package.hpp"

#include <windows.h>

#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace ib::builder {
namespace {
// Copied into the new package: small, and the copy that stays behind is a second one until the end.
constexpr const wchar_t* kSettings[] = {L"controles.txt", L"configuracoes.toml"};
// Moved by name: no second copy on the disk, whatever their size.
constexpr const wchar_t* kFolders[] = {L"mods", L"bugs", L"logs"};
constexpr int kAttempts = 20;

std::string text(const fs::path& p) {
    const auto u8 = p.u8string();
    return {u8.begin(), u8.end()};
}

// Whether the name is taken. A link to a folder that is away (another disk) counts, and so does what cannot be read.
bool present(const fs::path& p) {
    std::error_code ec;
    return fs::symlink_status(p, ec).type() != fs::file_type::not_found;
}

// A rename, tried again for a while: a file just written can stay locked for a moment (scanners).
std::error_code move(const fs::path& from, const fs::path& to, std::chrono::milliseconds pause, int attempts = kAttempts) {
    std::error_code ec;
    for (int attempt = 0;; ++attempt) {
        ec.clear();
        fs::rename(from, to, ec);
        if (!ec || attempt + 1 >= attempts) return ec;
        std::this_thread::sleep_for(pause);
    }
}

// The system's own message, in UTF-8 as the rest of the log.
std::string reason(const std::error_code& ec) {
    wchar_t message[512];
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, DWORD(ec.value()), 0,
                                   message, DWORD(std::size(message)), nullptr);
    std::wstring line(message, n);
    while (!line.empty() && (line.back() == L'\r' || line.back() == L'\n' || line.back() == L'.')) line.pop_back();
    return text(line) + " (" + std::to_string(ec.value()) + ")";
}

fs::path asideName(const fs::path& dest) {
    return dest.parent_path() / (dest.filename().wstring() + L".old-" +
                                 std::to_wstring(std::chrono::system_clock::now().time_since_epoch().count()));
}
}

void installPackage(const fs::path& stage, const fs::path& dest, const Log& log, std::chrono::milliseconds pause) {
    const bool update = present(dest);
    if (update && !fs::exists(dest / L"Illbleed.exe"))
        throw std::runtime_error("refusing to replace " + text(dest) + ": not a game installation");

    if (update) {
        if (fs::exists(dest / L"save"))
            fs::copy(dest / L"save", stage / L"save", fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        for (const wchar_t* name : kSettings)
            if (fs::exists(dest / name)) fs::copy_file(dest / name, stage / name, fs::copy_options::overwrite_existing);
        // Language packs that the new package does not have (the player's own); its own ones replace the older ones.
        if (fs::is_directory(dest / L"idiomas")) {
            fs::create_directories(stage / L"idiomas");
            for (const auto& pack : fs::directory_iterator(dest / L"idiomas"))
                if (!present(stage / L"idiomas" / pack.path().filename()))
                    fs::copy(pack.path(), stage / L"idiomas" / pack.path().filename(), fs::copy_options::recursive);
        }
        // The package has none of these; what its test left there would take the place of the player's.
        for (const wchar_t* name : kFolders) fs::remove_all(stage / name);
    }

    const fs::path aside = asideName(dest);
    if (update)
        if (const auto ec = move(dest, aside, pause, 6))
            throw std::runtime_error("the installed game is in use, or its folder cannot be changed: " + reason(ec));

    std::vector<const wchar_t*> moved;
    // Back to the way it was, in the opposite order. `placed`: the new game already has the folder's name.
    auto undo = [&](const std::string& why, bool placed) {
        std::string stuck;
        auto back = [&](const fs::path& from, const fs::path& to) {
            if (stuck.empty())
                if (const auto ec = move(from, to, pause)) stuck = text(from) + ": " + reason(ec);
        };
        for (auto name = moved.rbegin(); name != moved.rend(); ++name) back(dest / *name, aside / *name);
        if (placed) back(dest, stage);
        if (update) back(aside, dest);
        if (!stuck.empty())
            throw std::runtime_error(why + "; the previous game could not be put back (" + stuck +
                                     "). Nothing was deleted: it is in " + text(aside) +
                                     " and returns the next time you recompile to this folder");
        throw std::runtime_error(why + (update ? "; the previous game was put back" : ""));
    };

    if (const auto ec = move(stage, dest, pause)) undo("cannot move the new game into place: " + reason(ec), false);
    if (!update) return;
    for (const wchar_t* name : kFolders) {
        if (!present(aside / name)) continue;
        if (const auto ec = move(aside / name, dest / name, pause)) undo("cannot keep " + text(name) + ": " + reason(ec), true);
        moved.push_back(name);
        log("kept: " + text(name));
    }

    // Only what the disc and the compiler make again is left there.
    std::error_code ec;
    fs::remove_all(aside, ec);
    if (ec) log("the previous version could not be removed from " + text(aside) + ": " + reason(ec));
}

void recoverInstallation(const fs::path& dest, const Log& log) {
    try {
        const std::wstring prefix = dest.filename().wstring() + L".old-";
        std::vector<fs::path> left;
        for (const auto& entry : fs::directory_iterator(dest.parent_path()))
            if (entry.path().filename().wstring().starts_with(prefix) && entry.is_directory()) left.push_back(entry.path());
        // The newest first: the names end in the time.
        std::sort(left.begin(), left.end(), [](const fs::path& a, const fs::path& b) {
            const auto x = a.wstring(), y = b.wstring();
            return x.size() != y.size() ? x.size() > y.size() : x > y;
        });
        for (const auto& aside : left) {
            if (!present(dest)) {
                if (!fs::exists(aside / L"Illbleed.exe")) continue;
                const auto ec = move(aside, dest, std::chrono::milliseconds(500), 6);
                log(ec ? "the game left in " + text(aside) + " could not return: " + reason(ec)
                       : "an earlier installation stopped halfway: the game returned from " + text(aside));
                continue;
            }
            for (const wchar_t* name : kFolders) {
                if (!present(aside / name)) continue;
                std::vector<std::pair<fs::path, fs::path>> moves;
                if (!present(dest / name)) moves.emplace_back(aside / name, dest / name);
                else if (fs::is_directory(aside / name) && fs::is_directory(dest / name))
                    for (const auto& entry : fs::directory_iterator(aside / name))
                        if (!present(dest / name / entry.path().filename()))
                            moves.emplace_back(entry.path(), dest / name / entry.path().filename());
                for (const auto& [from, to] : moves) {
                    const auto ec = move(from, to, std::chrono::milliseconds(500), 2);
                    log((ec ? "could not bring back " : "brought back ") + text(from) + (ec ? ": " + reason(ec) : ""));
                }
            }
            log("left from an earlier installation, not used any more: " + text(aside));
        }
    } catch (const std::exception& e) {
        log(std::string("looking for an interrupted installation: ") + e.what());
    }
}

} // namespace ib::builder

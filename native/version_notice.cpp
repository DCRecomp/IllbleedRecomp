// SPDX-License-Identifier: MIT
#include "ib/version_notice.hpp"

#include <atomic>
#include <charconv>
#include <chrono>
#include <mutex>
#include <system_error>
#include <thread>

#ifdef _WIN32
#include "ib/https_get.hpp"

#include <windows.h>
#endif

namespace ib::native {

std::optional<Version> parseVersion(std::string_view text) {
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
    Version v;
    const auto number = [&text](uint32_t& out) {
        if (text.empty() || text.front() < '0' || text.front() > '9') return false;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
        if (error != std::errc{}) return false;
        text.remove_prefix(size_t(end - text.data()));
        return true;
    };
    size_t count = 0;
    do {
        if (count == v.parts.size() || !number(v.parts[count++])) return {};
        if (text.empty() || text.front() != '.') break;
        text.remove_prefix(1);
    } while (true);
    if (count < 2) return {};
    if (!text.empty() && text.front() == '-') {
        text.remove_prefix(1);
        if (!number(v.revision)) return {};
    }
    return text.empty() ? std::optional(v) : std::nullopt;
}

bool isNewer(std::string_view other, std::string_view mine) {
    const auto a = parseVersion(other), b = parseVersion(mine);
    return a && b && *a > *b;
}

namespace {
void keepNewest(std::string& best, const std::string& found) {
    if (parseVersion(found) && (best.empty() || isNewer(found, best))) best = found;
}

#ifdef _WIN32
// ProductVersion of a program of this project.
std::string programVersion(const std::filesystem::path& program) {
    std::vector<char> info(GetFileVersionInfoSizeW(program.c_str(), nullptr));
    if (info.empty() || !GetFileVersionInfoW(program.c_str(), 0, DWORD(info.size()), info.data())) return {};
    const auto text = [&info](const wchar_t* key) {
        void* value = nullptr;
        UINT size = 0;
        std::string out;
        if (VerQueryValueW(info.data(), key, &value, &size) && size)
            for (const auto* c = static_cast<const wchar_t*>(value); size-- && *c; ++c) out += *c < 128 ? char(*c) : '?';
        return out;
    };
    if (text(L"\\StringFileInfo\\040904B0\\ProductName") != "Illbleed Recompiled") return {};
    return text(L"\\StringFileInfo\\040904B0\\ProductVersion");
}
#endif
} // namespace

std::string builderVersionNear(const std::filesystem::path& gameDir) {
    std::string best;
#ifdef _WIN32
    std::filesystem::path folder = gameDir;
    for (int level = 0; level < 3; ++level) {
        for (const wchar_t* name : {L"ib-builder.exe", L"Illbleed-Recompiler.exe"}) keepNewest(best, programVersion(folder / name));
        const auto parent = folder.parent_path();
        if (parent == folder) break;
        folder = parent;
    }
#else
    (void)gameDir;
#endif
    return best;
}

std::string newestRelease(std::string_view json) {
    // Only what the list needs: "tag_name" and "draft" of each object of the outer list, whatever is inside them.
    std::string best, open, key, tag; // open: the brackets not closed yet
    bool isKey = false, published = false, complete = false;
    for (size_t i = 0; i < json.size(); ++i) {
        const char c = json[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (complete || (open.empty() && c != '[')) return {};
        if (c == '"') {
            std::string text;
            for (++i; i < json.size() && json[i] != '"'; ++i) {
                text += json[i];
                if (json[i] == '\\' && ++i < json.size()) text += json[i];
            }
            if (i >= json.size()) return {};
            if (open != "[{") continue;
            if (isKey) key = text;
            else if (key == "tag_name") tag = text;
        } else if (c == '[' || c == '{') {
            open += c;
            if (open == "[{") { key.clear(); tag.clear(); isKey = true; published = false; }
        } else if (c == ']' || c == '}') {
            if (open.back() != (c == ']' ? '[' : '{')) return {};
            if (open == "[{" && published) keepNewest(best, tag);
            open.pop_back();
            complete = open.empty();
        } else if (open == "[{") {
            if (c == ':') isKey = false;
            else if (c == ',') isKey = true;
            else if (key == "draft" && !isKey && json.substr(i, 5) == "false") published = true;
        }
    }
    return complete ? best : std::string();
}

bool insideLauncher() {
#ifdef _WIN32
    wchar_t value[8] = {};
    const DWORD size = GetEnvironmentVariableW(L"RECOMPLAUNCHER", value, 8);
    return size && std::wstring_view(value) != L"0"; // a longer value leaves the text empty and counts as inside
#else
    return false;
#endif
}

struct OnlineVersion::Answer {
    std::mutex lock;
    std::string version;
    std::atomic<bool> finished{false};
};

void OnlineVersion::start(const std::string& url) {
    if (answer_) return;
    answer_ = std::make_shared<Answer>();
#ifdef _WIN32
    try {
        // Not joined: the game closes without waiting for the server.
        std::thread([answer = answer_, url] {
            try {
                const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
                std::string text;
                httpsGet(url, L"Illbleed-Recompiled", {4u << 20, 4000, 4000}, [&text](const char* bytes, size_t count) { text.append(bytes, count); },
                         [end] { return std::chrono::steady_clock::now() > end; });
                std::string version = newestRelease(text);
                const std::lock_guard hold(answer->lock);
                answer->version = std::move(version);
            } catch (const std::exception&) {} // no internet, no answer, another answer: nothing to say
            answer->finished = true;
        }).detach();
        return;
    } catch (const std::system_error&) {}
#else
    (void)url;
#endif
    answer_->finished = true;
}

bool OnlineVersion::finished() const { return answer_ && answer_->finished; }

std::string OnlineVersion::newest() const {
    if (!finished()) return {};
    const std::lock_guard hold(answer_->lock);
    return answer_->version;
}

std::wstring versionWarning(const std::string& game, const std::string& builder, const std::string& online, bool launcher, bool portuguese) {
    const auto wide = [](const std::string& text) {
        std::wstring out(text.begin(), text.end());
        return !out.empty() && (out[0] == L'v' || out[0] == L'V') ? out.substr(1) : out;
    };
    if (isNewer(builder, game)) {
        if (portuguese)
            return L"Versão " + wide(builder) + L" baixada, mas o jogo ainda é a " + wide(game) + L".\n" +
                   (launcher ? L"Gere o jogo de novo pelo launcher, com a imagem do disco configurada." : L"Gere o jogo de novo pelo Builder.");
        return L"Version " + wide(builder) + L" was downloaded, but the game is still " + wide(game) + L".\n" +
               (launcher ? L"Build the game again in the launcher, with the disc image set." : L"Build the game again with the Builder.");
    }
    if (isNewer(online, game))
        return portuguese ? L"Há uma versão nova: " + wide(online) + L". Esta é a " + wide(game) + L".\ngithub.com/DCRecomp/IllbleedRecomp/releases"
                          : L"There is a new version: " + wide(online) + L". This is " + wide(game) + L".\ngithub.com/DCRecomp/IllbleedRecomp/releases";
    return {};
}

bool mainMenuIn(const std::vector<uint8_t>& ram) {
    // The state of the title program, in 0x8c1a5c30: 0 to 2 the opening animation, 3 PRESS START, 4 the menu, 5 and 6
    // an item was chosen, 7 it left (kept in the movies, the other screens and play), 8 back to the opening.
    constexpr size_t kState = 0x1a5c30;
    if (ram.size() != 0x1000000) return false;
    const uint32_t state = ram[kState] | uint32_t(ram[kState + 1]) << 8 | uint32_t(ram[kState + 2]) << 16 | uint32_t(ram[kState + 3]) << 24;
    return state == 3 || state == 4;
}

} // namespace ib::native

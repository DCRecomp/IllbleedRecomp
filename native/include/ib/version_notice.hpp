// SPDX-License-Identifier: MIT
#pragma once
// The version in the game's main menu, and the line that says when there is a newer one: a Builder already
// downloaded next to the game (the game was not compiled again with it), or a release published on GitHub.
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ib::native {

// 0.15.3, v0.15.3 or 0.9.7-18, compared by number: 0.9.7-9 is older than 0.9.7-18.
struct Version {
    std::array<uint32_t, 4> parts{};
    uint32_t revision = 0; // after the "-"
    auto operator<=>(const Version&) const = default;
};
std::optional<Version> parseVersion(std::string_view text); // empty for anything else
// Both can be read and `other` is the newer one.
bool isNewer(std::string_view other, std::string_view mine);

// The newest version among Builders in the folder of the game or in the two above it (the Builder installs the game
// in <its folder>\jogo\Illbleed when RecompLauncher starts it). It comes from the program itself, not from a file
// beside it. "" when there is none or it does not say its version.
std::string builderVersionNear(const std::filesystem::path& gameDir);

// The newest version in GitHub's list of releases, pre-releases included and drafts not. "" when the text is not a
// whole list or nothing in it has a version.
std::string newestRelease(std::string_view json);

// RecompLauncher started the game (RECOMPLAUNCHER=1). It installs every release itself and does not allow a game to
// look for updates.
bool insideLauncher();

// Asks GitHub for the list of releases once, in the background. Nothing about the player or the PC is sent, nothing
// is downloaded, and an error of any kind is the same as no new version.
class OnlineVersion {
public:
    static constexpr const char* kReleases = "https://api.github.com/repos/DCRecomp/IllbleedRecomp/releases?per_page=10";
    void start(const std::string& url = kReleases);
    bool started() const { return answer_ != nullptr; }
    bool finished() const;
    std::string newest() const; // "" until an answer comes
private:
    struct Answer;
    std::shared_ptr<Answer> answer_; // the thread keeps it when the game closes first
};

// The warning to show, or "". The Builder that is already here comes first, and alone. In the launcher the game is
// built again by the launcher itself, which needs the disc image set there.
std::wstring versionWarning(const std::string& game, const std::string& builder, const std::string& online, bool launcher, bool portuguese);

// The title or the main menu of the disc is on the screen: PRESS START, or NEW GAME / LOAD GAME / OPTIONS. Only
// reads the game's main memory; false in the opening, the movies, the other screens and play.
bool mainMenuIn(const std::vector<uint8_t>& ram);

} // namespace ib::native

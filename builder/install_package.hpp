// SPDX-License-Identifier: MIT
#pragma once
// The last step of the Builder: the new game takes the place of the installed one.
//
// What the player keeps in the game's folder stays: the saves and the settings are copied into the new package
// before anything is touched, and mods\, bugs\ and logs\ (which may hold gigabytes) are moved by name, on the same
// disk, only after the new game is in place. Until all of that is done the previous installation is whole in
// Illbleed.old-<time>, which nothing deletes before then. When a step fails, everything goes back to where it was.
#include <chrono>
#include <filesystem>
#include <functional>
#include <string>

namespace ib::builder {

using Log = std::function<void(const std::string&)>;

// Puts `stage` in the place of `dest`. Throws std::runtime_error when it cannot, with the previous game in its place.
// `pause`: between two tries of a rename that fails.
void installPackage(const std::filesystem::path& stage, const std::filesystem::path& dest, const Log& log,
                    std::chrono::milliseconds pause = std::chrono::milliseconds(500));

// Puts right what an interrupted installation left (also one of 0.15.0 or older, which did not go back by itself):
// a missing `dest` returns from its Illbleed.old-<time>, and mods\, bugs\ and logs\ that stayed behind in one are
// moved to `dest` where it has nothing with that name. It deletes nothing and never throws.
void recoverInstallation(const std::filesystem::path& dest, const Log& log);

} // namespace ib::builder

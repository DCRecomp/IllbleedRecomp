// SPDX-License-Identifier: MIT
#pragma once
// Builder: from the user's Illbleed disc to a native Illbleed.exe, on the
// user's machine. Steps: validate the inputs, find the compiler, prepare the
// disc tracks (GDI as is, CHD through chdman), read and check the boot file
// against the supported edition, translate it to C++20, configure and compile
// the game with CMake, stage the package, verify it headless, then replace
// the installed copy (install_package.hpp: saves, settings, mods\, bugs\ and
// logs\ stay). A failure leaves the previous installation as it was.
//
// Output in <out>:
//   Illbleed\     installed game (Illbleed.exe, data\ with the disc files and index, save\,
//                 idiomas\ with the language packs, and the player's mods\, bugs\ and logs\)
//   .ib-build\    work: generated C++, staging and builder.log
// CMake build tree: %LOCALAPPDATA%\IllbleedRecomp\build\<hash of out> (short path for MSVC).
#include "ib/game_settings.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ib::builder {

enum class Step { Validate, Toolchain, Disc, Identity, Extract, Recompile, Configure, Compile, Package, Verify, Install, Done };
const char* stepName(Step step);

struct Request {
    std::filesystem::path disc;     // .gdi or .chd
    std::filesystem::path outDir;   // created when missing
    std::filesystem::path kitDir;   // sources of the game and runtime; empty = default
    std::filesystem::path recomp;   // ib-recomp.exe; empty = default
    std::filesystem::path chdman;   // chdman.exe for CHD input; empty = IB_CHDMAN, next to the Builder, PATH
    // Where the game keeps its saves (instalacao.toml in the package): Keep leaves
    // the choice of an existing installation (the save\ folder of the game when new).
    enum class Saves { Keep, Install, Documents } saves = Saves::Keep;
    // The edition (instalacao.toml): Keep leaves the one of an existing installation, Original when new.
    enum class Edition { Keep, Original, Remastered } edition = Edition::Keep;
    // The language of the game's texts ([idioma] in configuracoes.toml); nothing leaves the player's choice.
    std::optional<native::Language> language;
    // Portable toolchain (Zig, CMake and Ninja downloaded once to the user cache)
    // instead of Visual Studio.
    bool portableCompiler = false;
    // Set from another thread to stop the build: the running tool is terminated
    // and the previous installation stays untouched.
    const std::atomic<bool>* cancel = nullptr;
};

struct Callbacks {
    std::function<void(Step)> step;
    std::function<void(const std::string&)> log;
    // Share of the whole run, 0..1, only moving forward (the compile step
    // advances with the build tool's [n/m] lines).
    std::function<void(double)> progress;
};

// Share of the whole run at the start of each step.
double stepShare(Step step);

struct Result {
    bool ok = false, cancelled = false;
    std::string error;
    Step failedStep = Step::Done; // the step that failed (for the user message)
    std::filesystem::path installed; // <out>\Illbleed\Illbleed.exe on success
};

Result build(const Request& request, const Callbacks& callbacks);

// What the installation of this request records: the choices made now, over the ones of `installed`.
native::Installation installationFor(const Request& request, const std::filesystem::path& installed);

// The language packs of the game after an installation of this kit over `installed`: the ones of the kit
// (mods-padrao\) and the ones that only the installation has. An empty kitDir is the default one.
std::vector<native::LanguagePack> languagePacksFor(const std::filesystem::path& kitDir, const std::filesystem::path& installed);
// Default for a new installation: the language of Windows, only when this kit has its pack.
native::Language defaultGameLanguage(uint16_t windowsUiLanguage, const std::vector<native::LanguagePack>& packs);
std::optional<native::Language> installGameLanguage(std::optional<native::Language> chosen, bool update,
                                                    uint16_t windowsUiLanguage, const std::vector<native::LanguagePack>& packs);
// The kit's packs into <stage>\idiomas.
void copyLanguagePacks(const std::filesystem::path& kitDir, const std::filesystem::path& stage,
                       const std::function<void(const std::string&)>& log);
// The language in the installation's configuracoes.toml: only that line changes. False when it could not be written.
bool chooseLanguage(const std::filesystem::path& installed, native::Language language);

} // namespace ib::builder

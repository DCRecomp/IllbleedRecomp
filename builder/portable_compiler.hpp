// SPDX-License-Identifier: MIT
#pragma once
// Portable compiler for Windows (RecompLauncher option "Use the portable
// compiler"): without Visual Studio, the Builder downloads the official Zig
// 0.13.0 (Clang 18 for x86_64-windows-gnu with mingw-w64 and libc++), CMake
// 3.30.5 and Ninja 1.12.1, checks each download against the SHA-256 pinned
// here, and assembles a toolchain folder in the user cache, shared by every
// installation. Same design as the Blue Stinger Builder's portable compiler.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace ib::builder::portable {

inline constexpr const char kVersion[] = "zig-0.13.0-cmake-3.30.5-ninja-1.12.1";

struct Piece {
    const char* name;
    const char* file;
    const char* url;    // HTTPS only
    const char* sha256; // published by the project (Ninja: measured; its release has no checksum)
    uint64_t bytes;
    const char* license;
};

inline constexpr Piece kPieces[] = {
    {"Zig 0.13.0", "zig-windows-x86_64-0.13.0.zip", "https://ziglang.org/download/0.13.0/zig-windows-x86_64-0.13.0.zip",
     "d859994725ef9402381e557c60bb57497215682e355204d754ee3df75ee3c158", 79163968, "MIT; LLVM: Apache-2.0 WITH LLVM-exception"},
    {"CMake 3.30.5", "cmake-3.30.5-windows-x86_64.zip",
     "https://github.com/Kitware/CMake/releases/download/v3.30.5/cmake-3.30.5-windows-x86_64.zip",
     "5ab6e1faf20256ee4f04886597e8b6c3b1bd1297b58a68a58511af013710004b", 45417243, "BSD-3-Clause"},
    {"Ninja 1.12.1", "ninja-1.12.1-win.zip", "https://github.com/ninja-build/ninja/releases/download/v1.12.1/ninja-win.zip",
     "f550fec705b6d6ff58f2db3c374c2277a37691678d6aba463adcbb129108467a", 275425, "Apache-2.0"},
};

// <cache>\compilador\<kVersion>, with <cache> = IB_BUILDER_CACHE or %LOCALAPPDATA%\IllbleedRecomp.
std::filesystem::path defaultFolder();

struct Tools {
    std::filesystem::path cmake, ninja, toolchainFile;
};

// The folder is complete (tools present and the version stamp matches).
bool ready(const std::filesystem::path& folder);

// Makes the folder ready: downloads what is missing (checked by SHA-256),
// extracts it with the Windows tar and writes the CMake toolchain file.
// `run` executes a command line and returns its exit code. Throws
// std::runtime_error with a message for the user.
Tools prepare(const std::filesystem::path& folder, const std::function<void(const std::string&)>& log,
              const std::function<int(const std::vector<std::wstring>&)>& run, const std::function<bool()>& cancelled = {});

// Leaves `piece` in `downloads`: kept when the file there already has the right SHA-256, else downloaded to
// "<file>.part", checked and only then renamed. `get` writes the piece to the path it is given; `prepare` passes
// downloadHttps. Throws std::runtime_error with a message for the user.
using Get = std::function<void(const Piece& piece, const std::filesystem::path& to)>;
void fetch(const Piece& piece, const std::filesystem::path& downloads, const std::function<void(const std::string&)>& log, const Get& get);

// SHA-256 of a file in lowercase hex (empty when it cannot be read).
std::string fileSha256(const std::filesystem::path& file);

} // namespace ib::builder::portable

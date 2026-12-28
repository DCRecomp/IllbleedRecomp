// SPDX-License-Identifier: MIT
#include "portable_compiler.hpp"

#include "https_download.hpp"
#include "util/hash.h"

#include <windows.h>

#include <fstream>
#include <stdexcept>

namespace ib::builder::portable {
namespace fs = std::filesystem;
namespace {

void write(const fs::path& p, const std::string& text) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
    if (!out) throw std::runtime_error("cannot write " + p.string());
}

// CMake toolchain: Zig's Clang as the C, C++ and resource compiler, its ar and
// ranlib through small .cmd wrappers, nothing found outside the folder.
const char* const kToolchain = R"(# Illbleed Builder: portable compiler (Zig 0.13.0, target x86_64-windows-gnu)
get_filename_component(_ib_tc "${CMAKE_CURRENT_LIST_DIR}" ABSOLUTE)
set(_ib_zig "${_ib_tc}/zig/zig.exe")
set(CMAKE_C_COMPILER "${_ib_zig}")
set(CMAKE_C_COMPILER_ARG1 "cc -target x86_64-windows-gnu -mcpu=baseline -g0")
set(CMAKE_CXX_COMPILER "${_ib_zig}")
set(CMAKE_CXX_COMPILER_ARG1 "c++ -target x86_64-windows-gnu -mcpu=baseline -g0")
set(CMAKE_ASM_COMPILER "${_ib_zig}")
set(CMAKE_ASM_COMPILER_ARG1 "cc -target x86_64-windows-gnu -mcpu=baseline -g0")
set(CMAKE_RC_COMPILER "${_ib_zig}")
set(CMAKE_AR "${_ib_tc}/bin/ib-ar.cmd" CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB "${_ib_tc}/bin/ib-ranlib.cmd" CACHE FILEPATH "" FORCE)
set(CMAKE_USER_MAKE_RULES_OVERRIDE "${_ib_tc}/ib-rules.cmake")
set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)
set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH OFF)
set(CMAKE_FIND_PACKAGE_NO_PACKAGE_REGISTRY ON)
)";
const char* const kRules = R"(# resources through Zig's resource compiler (rc.exe syntax; the .res goes straight to the linker)
set(CMAKE_RC_COMPILE_OBJECT "<CMAKE_RC_COMPILER> rc <DEFINES> <INCLUDES> <FLAGS> /fo <OBJECT> -- <SOURCE>")
set(CMAKE_RC_OUTPUT_EXTENSION .res)
)";

// Moves the single top folder of an extracted archive to `to`.
void lift(const fs::path& extracted, const fs::path& to) {
    fs::path top;
    int entries = 0;
    for (const auto& e : fs::directory_iterator(extracted)) { top = e.path(); ++entries; }
    if (entries != 1 || !fs::is_directory(top)) throw std::runtime_error("unexpected archive layout in " + extracted.string());
    fs::rename(top, to);
    fs::remove_all(extracted);
}

// Cross-process lock: one installation assembles the folder at a time.
struct Lock {
    HANDLE mutex;
    Lock() : mutex(CreateMutexW(nullptr, FALSE, L"Local\\IllbleedRecompPortableCompiler")) {
        if (mutex) WaitForSingleObject(mutex, INFINITE);
    }
    ~Lock() {
        if (mutex) { ReleaseMutex(mutex); CloseHandle(mutex); }
    }
};

} // namespace

std::string fileSha256(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    bs::util::Sha256 h;
    std::vector<char> buffer(1 << 20);
    while (in) {
        in.read(buffer.data(), std::streamsize(buffer.size()));
        if (in.gcount() > 0) h.update(buffer.data(), size_t(in.gcount()));
    }
    return h.hexdigest();
}

fs::path defaultFolder() {
    wchar_t value[MAX_PATH * 2];
    fs::path root;
    if (GetEnvironmentVariableW(L"IB_BUILDER_CACHE", value, DWORD(std::size(value)))) root = value;
    else if (GetEnvironmentVariableW(L"LOCALAPPDATA", value, DWORD(std::size(value)))) root = fs::path(value) / L"IllbleedRecomp";
    else throw std::runtime_error("LOCALAPPDATA is not set");
    return root / L"compilador" / kVersion;
}

bool ready(const fs::path& folder) {
    std::ifstream stamp(folder / "VERSAO.txt");
    std::string version;
    std::getline(stamp, version);
    return version == kVersion && fs::exists(folder / "zig" / "zig.exe") && fs::exists(folder / "cmake" / "bin" / "cmake.exe") &&
           fs::exists(folder / "ninja.exe") && fs::exists(folder / "ib-toolchain.cmake");
}

void fetch(const Piece& piece, const fs::path& downloads, const std::function<void(const std::string&)>& log, const Get& get) {
    const fs::path file = downloads / piece.file;
    if (fileSha256(file) == piece.sha256) return;
    log(std::string("downloading ") + piece.name + " (" + std::to_string(piece.bytes / (1024 * 1024)) + " MB) from " + piece.url);
    const fs::path part = fs::path(file).concat(L".part");
    fs::remove(part);
    try {
        get(piece, part);
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("download failed: ") + piece.name + " (" + e.what() + ")");
    }
    if (fileSha256(part) != piece.sha256) {
        fs::remove(part);
        throw std::runtime_error(std::string("the download of ") + piece.name + " does not match its published SHA-256");
    }
    fs::rename(part, file);
}

Tools prepare(const fs::path& folder, const std::function<void(const std::string&)>& log,
              const std::function<int(const std::vector<std::wstring>&)>& run, const std::function<bool()>& cancelled) {
    const Tools tools{folder / "cmake" / "bin" / "cmake.exe", folder / "ninja.exe", folder / "ib-toolchain.cmake"};
    Lock lock;
    if (ready(folder)) {
        log("portable compiler: " + folder.string());
        return tools;
    }
    const fs::path downloads = fs::path(folder).concat(L".downloads");
    const fs::path building = fs::path(folder).concat(L".new");
    fs::create_directories(downloads);
    for (const Piece& piece : kPieces)
        fetch(piece, downloads, log, [&](const Piece& p, const fs::path& to) {
            uint64_t next = p.bytes / 4;
            downloadHttps(p.url, to, p.bytes, cancelled, [&](uint64_t received) {
                if (received < next) return;
                log(std::string(p.name) + ": " + std::to_string(received * 100 / p.bytes) + "%");
                next = received + p.bytes / 4;
            });
        });
    fs::remove_all(building);
    fs::create_directories(building / "bin");
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    const fs::path tar = fs::path(system) / L"tar.exe";
    if (!fs::exists(tar)) throw std::runtime_error("tar.exe was not found (Windows 10 1803 or newer is required)");
    auto extract = [&](const Piece& piece, const fs::path& into) {
        log(std::string("extracting ") + piece.name);
        fs::create_directories(into);
        if (run({tar.wstring(), L"-xf", (downloads / piece.file).wstring(), L"-C", into.wstring()}))
            throw std::runtime_error(std::string("cannot extract ") + piece.name);
    };
    extract(kPieces[0], building / "zig.x");
    lift(building / "zig.x", building / "zig");
    extract(kPieces[1], building / "cmake.x");
    lift(building / "cmake.x", building / "cmake");
    extract(kPieces[2], building);
    write(building / "bin" / "ib-ar.cmd", "@\"%~dp0..\\zig\\zig.exe\" ar %*\r\n");
    write(building / "bin" / "ib-ranlib.cmd", "@\"%~dp0..\\zig\\zig.exe\" ranlib %*\r\n");
    write(building / "ib-toolchain.cmake", kToolchain);
    write(building / "ib-rules.cmake", kRules);
    std::string notice = "Illbleed Builder portable compiler\n";
    for (const Piece& piece : kPieces)
        notice += std::string(piece.name) + ": " + piece.url + " (" + piece.license + ")\n";
    write(building / "LEIA-ME.txt", notice);
    write(building / "VERSAO.txt", std::string(kVersion) + "\n");
    fs::remove_all(folder);
    fs::rename(building, folder);
    if (!ready(folder)) throw std::runtime_error("the portable compiler folder is incomplete: " + folder.string());
    log("portable compiler ready: " + folder.string());
    return tools;
}

} // namespace ib::builder::portable

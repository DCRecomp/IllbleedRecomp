// SPDX-License-Identifier: MIT
// ib-builder: command-line Builder (same steps as Illbleed-Recompiler.exe).
//   --disc DISC --out FOLDER      required
//   --saves-portatil              saves in the game folder (Illbleed\save)
//   --saves-documentos            saves in Documentos\DC-Recomp\Illbleed\saves (alias: --documentos)
//   --edicao original|remastered  defaults of the settings; without it, the installed edition stays
//   --idioma-jogo TAG             language of the game's texts: en, pt-BR, es, fr, ru, ja or zh-CN; without it, the
//                                 player's choice stays (English when new). Without its pack the game is in English
//   --compilador-portatil         without Visual Studio: Zig, CMake and Ninja downloaded once
//   --progresso-launcher          progress as "progress <0..1> <step>" (RecompLauncher prepare step)
//   --kit DIR --recomp EXE --chdman EXE   development overrides
#include "builder_core.hpp"

#include <cstdio>
#include <iostream>
#include <string>

namespace {
const char* stepLabel(ib::builder::Step s) {
    using S = ib::builder::Step;
    switch (s) {
    case S::Validate: return "Checking the inputs";
    case S::Toolchain: return "Finding the compiler";
    case S::Disc: return "Reading the disc";
    case S::Identity: return "Checking the game edition";
    case S::Extract: return "Extracting the game files";
    case S::Recompile: return "Translating the game to C++";
    case S::Configure: return "Preparing the build";
    case S::Compile: return "Compiling the game";
    case S::Package: return "Packaging";
    case S::Verify: return "Testing the game";
    case S::Install: return "Installing";
    default: return "Done";
    }
}
}

int wmain(int argc, wchar_t** argv) {
    ib::builder::Request req;
    bool launcherProgress = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        auto next = [&]() -> std::filesystem::path {
            if (i + 1 >= argc) { std::wcerr << L"missing value for " << a << L'\n'; std::exit(2); }
            return argv[++i];
        };
        if (a == L"--disc") req.disc = next();
        else if (a == L"--out") req.outDir = next();
        else if (a == L"--kit") req.kitDir = next();
        else if (a == L"--recomp") req.recomp = next();
        else if (a == L"--chdman") req.chdman = next();
        else if (a == L"--saves-portatil") req.saves = ib::builder::Request::Saves::Install;
        else if (a == L"--saves-documentos" || a == L"--documentos") req.saves = ib::builder::Request::Saves::Documents;
        else if (a == L"--edicao") {
            const std::wstring edition = next().wstring();
            if (edition == L"original") req.edition = ib::builder::Request::Edition::Original;
            else if (edition == L"remastered") req.edition = ib::builder::Request::Edition::Remastered;
            else { std::wcerr << L"--edicao: original or remastered, not " << edition << L'\n'; return 2; }
        }
        else if (a == L"--idioma-jogo") {
            const std::wstring tag = next().wstring();
            std::string plain;
            for (wchar_t c : tag) plain += c < 128 ? char(c) : '?';
            req.language = ib::native::languageOf(plain);
            if (!req.language) { std::wcerr << L"--idioma-jogo: en, pt-BR, es, fr, ru, ja or zh-CN, not " << tag << L'\n'; return 2; }
        }
        else if (a == L"--compilador-portatil") req.portableCompiler = true;
        else if (a == L"--progresso-launcher") launcherProgress = true;
        else {
            std::wcerr << L"usage: ib-builder --disc DISC.(gdi|chd) --out FOLDER [--saves-portatil | --saves-documentos]\n"
                          L"                  [--edicao original|remastered] [--idioma-jogo TAG] [--compilador-portatil] [--progresso-launcher] [--kit DIR] [--recomp EXE] [--chdman EXE]\n";
            return 2;
        }
    }
    if (req.disc.empty() || req.outDir.empty()) {
        std::wcerr << L"usage: ib-builder --disc DISC.(gdi|chd) --out FOLDER\n";
        return 2;
    }
    ib::builder::Step current = ib::builder::Step::Validate;
    ib::builder::Callbacks callbacks;
    callbacks.step = [&](ib::builder::Step s) { current = s; };
    callbacks.progress = [&](double share) {
        if (!launcherProgress) return;
        std::printf("progress %.3f %s\n", share, stepLabel(current));
        std::fflush(stdout);
    };
    callbacks.log = [&](const std::string& line) {
        if (!launcherProgress) std::cout << line << '\n';
    };
    const auto result = ib::builder::build(req, callbacks);
    if (!result.ok) {
        std::cerr << "build failed: " << result.error << '\n';
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}

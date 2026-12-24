// SPDX-License-Identifier: MIT
// IB17.0: the choices an installation records when it goes over another one.
#include "builder_core.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using ib::builder::Request;
using ib::builder::installationFor;
using ib::native::Edition;
using ib::native::Installation;

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const fs::path folder = argv[1];
    fs::create_directories(folder);
    const fs::path file = folder / "instalacao.toml";
    fs::remove(file); // of the last run of this test
    int failures = 0;
    auto check = [&](const Request& r, const Installation& expected, const char* what) {
        if (installationFor(r, folder) == expected) return;
        std::cerr << "FAIL: " << what << '\n';
        ++failures;
    };
    auto installed = [&](const std::string& text) { std::ofstream(file, std::ios::trunc) << text; };
    Request nothing, remastered, original, portable;
    remastered.edition = Request::Edition::Remastered;
    original.edition = Request::Edition::Original;
    portable.saves = Request::Saves::Install;

    check(nothing, {false, Edition::Original}, "a new installation is Original, saves in the game folder");
    check(remastered, {false, Edition::Remastered}, "a new Remastered installation");
    installed("saves = \"documentos\"\n"); // as 0.15.0 wrote it
    check(nothing, {true, Edition::Original}, "an older installation becomes Original and keeps its saves");
    check(remastered, {true, Edition::Remastered}, "changing the edition keeps the saves");
    installed(Installation{true, Edition::Remastered}.text());
    check(nothing, {true, Edition::Remastered}, "updating keeps the edition");
    check(portable, {false, Edition::Remastered}, "changing the saves keeps the edition");
    check(original, {true, Edition::Original}, "back to Original keeps the saves");
    if (!failures) std::cout << "builder choices ok\n";
    return failures ? 1 : 0;
}

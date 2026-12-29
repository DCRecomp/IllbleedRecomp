// SPDX-License-Identifier: MIT
// An installation over another one: what the player keeps in the game's folder stays, byte for byte, when it works
// and in each way it can fail (a file in use, the final swap of the folders, an interruption between two steps).
#include "install_package.hpp"

#include <windows.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using ib::builder::installPackage;
using ib::builder::recoverInstallation;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (ok) return;
    std::cerr << "FAIL: " << what << '\n';
    ++failures;
}

void write(const fs::path& file, const std::string& bytes) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes;
}
std::string read(const fs::path& file) {
    std::ifstream f(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
// Every file and folder below, with the bytes of the files.
using Tree = std::map<std::wstring, std::string>;
Tree tree(const fs::path& folder) {
    Tree out;
    if (!fs::exists(folder)) return out;
    for (const auto& e : fs::recursive_directory_iterator(folder))
        out[fs::relative(e.path(), folder).wstring()] = e.is_directory() ? "<folder>" : read(e.path());
    return out;
}
// Which file it is on the disk: the same after a move, another one after a copy.
uint64_t identity(const fs::path& file) {
    const HANDLE h = CreateFileW(file.c_str(), 0, 7, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    BY_HANDLE_FILE_INFORMATION info{};
    if (h == INVALID_HANDLE_VALUE) return 0;
    GetFileInformationByHandle(h, &info);
    CloseHandle(h);
    return uint64_t(info.nFileIndexHigh) << 32 | info.nFileIndexLow;
}
// A file that another program has open. `share` 0: not even its reading is shared.
struct InUse {
    HANDLE h = INVALID_HANDLE_VALUE;
    InUse() = default;
    explicit InUse(const fs::path& file, DWORD share = FILE_SHARE_READ) { open(file, share); }
    void open(const fs::path& file, DWORD share = FILE_SHARE_READ) {
        h = CreateFileW(file.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
        check(h != INVALID_HANDLE_VALUE, "the test opens " + file.string());
    }
    void close() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    ~InUse() { close(); }
};

// One case: an output folder with (or without) an old game, and a new package ready.
struct Case {
    fs::path out, dest, stage;
    std::vector<std::string> lines;
    ib::builder::Log log = [this](const std::string& l) { lines.push_back(l); };

    Case(const fs::path& root, const wchar_t* name, bool installed = true) : out(root / name), dest(out / L"Illbleed"), stage(out / L".ib-build" / L"stage") {
        fs::remove_all(out);
        fs::create_directories(out);
        package(stage, "new");
        if (!installed) return;
        package(dest, "old");
        player(dest);
    }
    static void package(const fs::path& where, const std::string& version) {
        write(where / L"Illbleed.exe", version + " game");
        write(where / L"data" / L"disc.index", version + " index");
        write(where / L"data" / (version + ".bin"), version);
        write(where / L"instalacao.toml", version + " choices");
    }
    static void player(const fs::path& where) {
        write(where / L"save" / L"vmu_a1.sav", std::string("save\0of the player", 18));
        write(where / L"controles.txt", "a = key:space\n");
        write(where / L"configuracoes.toml", "[tela]\nmodo = \"janela\"\n");
        write(where / L"mods" / L"Pacote de ação" / L"texturas" / L"nível 2" / L"64x64-0123.png", std::string("\x89PNG\r\n\x1a\n\0\0", 10));
        write(where / L"mods" / L"solto.txt", "");
        fs::create_directories(where / L"mods" / L"pasta vazia");
        write(where / L"bugs" / L"bug-20261227-101010" / L"relatorio.txt", "F5");
        write(where / L"logs" / L"illbleed.log", "log\r\n");
    }
    std::string install() {
        try { installPackage(stage, dest, log, 1ms); } catch (const std::exception& e) { return e.what(); }
        return {};
    }
    std::vector<fs::path> aside() const {
        std::vector<fs::path> found;
        for (const auto& e : fs::directory_iterator(out))
            if (e.path().filename().wstring().starts_with(L"Illbleed.old-")) found.push_back(e.path());
        return found;
    }
    // The new game, with everything of the player.
    void updated(const std::string& what) const {
        Tree expected;
        const fs::path model = out / L"model";
        package(model, "new");
        player(model);
        expected = tree(model);
        fs::remove_all(model);
        check(tree(dest) == expected, what + ": the new game with everything of the player, and nothing else");
    }
};

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    const fs::path root = fs::absolute(argv[1]);
    fs::create_directories(root);

    {
        Case c(root, L"nova", false);
        const auto package = tree(c.stage);
        check(c.install().empty() && tree(c.dest) == package, "a new installation is the package, without other folders");
        check(!fs::exists(c.dest / L"mods") && !fs::exists(c.dest / L"bugs") && c.aside().empty(), "and creates none of them");
    }
    {
        Case c(root, L"atualização");
        const fs::path texture = fs::path(L"mods") / L"Pacote de ação" / L"texturas" / L"nível 2" / L"64x64-0123.png";
        const auto file = identity(c.dest / texture);
        write(c.stage / L"logs" / L"illbleed.log", "of the package's own test");
        const auto error = c.install();
        check(error.empty(), "update: " + error);
        c.updated("update");
        check(c.aside().empty(), "update: the previous game is removed at the end");
        check(file && identity(c.dest / texture) == file, "update: the texture packs are moved, not copied");
        Case::package(c.stage, "new"); // changing the edition is the same step once more
        check(c.install().empty(), "second update");
        c.updated("second update");
    }
    {
        Case c(root, L"sem pastas");
        for (const wchar_t* name : {L"mods", L"bugs", L"logs", L"save"}) fs::remove_all(c.dest / name);
        check(c.install().empty() && !fs::exists(c.dest / L"mods") && !fs::exists(c.dest / L"logs") &&
                  read(c.dest / L"controles.txt") == "a = key:space\n", "an update without those folders");
    }
    {
        // Language packs: the new package's own replace the older ones, and the others stay.
        Case c(root, L"idiomas");
        write(c.dest / L"idiomas" / L"fr" / L"textos.tsv", "old");
        write(c.dest / L"idiomas" / L"fr" / L"velho.txt", "old");
        write(c.dest / L"idiomas" / L"ja" / L"textos.tsv", "of the player");
        write(c.stage / L"idiomas" / L"fr" / L"textos.tsv", "new");
        const auto error = c.install();
        check(error.empty() && tree(c.dest / L"idiomas") == Tree{{L"fr", "<folder>"}, {L"fr\\textos.tsv", "new"}, {L"ja", "<folder>"}, {L"ja\\textos.tsv", "of the player"}},
              "language packs over an update: " + error);
        fs::remove_all(c.dest / L"idiomas" / L"fr");
        Case::package(c.stage, "new");
        check(c.install().empty() && tree(c.dest / L"idiomas") == Tree{{L"ja", "<folder>"}, {L"ja\\textos.tsv", "of the player"}}, "and over a package without packs");
        fs::remove_all(c.dest / L"idiomas");
        c.updated("with language packs");
    }
    // The three ways a file in use stops it before or at the swap: everything stays where it was.
    for (const auto& [name, file, share, part] :
         {std::tuple{L"save em uso", L"save/vmu_a1.sav", DWORD(0), ""},
          std::tuple{L"textura em uso", L"mods/solto.txt", DWORD(FILE_SHARE_READ), "in use"},
          std::tuple{L"jogo aberto", L"Illbleed.exe", DWORD(FILE_SHARE_READ), "in use"}}) {
        Case c(root, name);
        const auto before = tree(c.dest);
        std::string error;
        {
            InUse other(c.dest / file, share);
            error = c.install();
        }
        check(!error.empty() && has(error, part), std::string("a file in use stops the installation: ") + error);
        check(tree(c.dest) == before && c.aside().empty(), "a file in use: the installed game is untouched");
        check(c.install().empty(), "and it works once the file is closed");
        c.updated("after the file was closed");
    }
    {
        Case c(root, L"troca");
        const auto before = tree(c.dest);
        std::string error;
        {
            InUse other(c.stage / L"data" / L"disc.index");
            error = c.install();
        }
        check(has(error, "cannot move the new game into place") && has(error, "was put back"), "failed swap: " + error);
        check(tree(c.dest) == before && c.aside().empty(), "failed swap: the previous game is back, with everything");
        check(c.install().empty(), "failed swap: the next try works");
        c.updated("after a failed swap");
    }
    {
        Case c(root, L"troca nova", false);
        InUse other(c.stage / L"data" / L"disc.index");
        const auto error = c.install();
        check(!error.empty() && !has(error, "put back") && !fs::exists(c.dest), "failed swap of a new installation: " + error);
    }
    {
        // After the swap: mods\ is already in the new game when bugs\ cannot follow.
        Case c(root, L"depois da troca");
        const auto before = tree(c.dest);
        std::string error;
        try {
            installPackage(c.stage, c.dest, [&](const std::string& l) {
                if (l == "kept: mods") write(c.dest / L"bugs" / L"in the way.txt", "");
            }, 1ms);
        } catch (const std::exception& e) { error = e.what(); }
        check(has(error, "cannot keep bugs") && has(error, "was put back"), "failure after the swap: " + error);
        check(tree(c.dest) == before && c.aside().empty(), "failure after the swap: the previous game is back, with everything");
    }
    {
        // Not even the way back works: nothing is deleted, the message says where it is, the next run puts it right.
        Case c(root, L"sem volta");
        InUse bug, texture;
        std::string error;
        try {
            installPackage(c.stage, c.dest, [&](const std::string& l) {
                if (l != "kept: mods") return;
                bug.open(c.aside().at(0) / L"bugs" / L"bug-20261227-101010" / L"relatorio.txt");
                texture.open(c.dest / L"mods" / L"solto.txt");
            }, 1ms);
        } catch (const std::exception& e) { error = e.what(); }
        bug.close();
        texture.close();
        check(has(error, "Nothing was deleted") && has(error, "Illbleed.old-"), "no way back: " + error);
        recoverInstallation(c.dest, c.log);
        c.updated("no way back, then the next run");
    }
    {
        // The previous game cannot be removed at the end: the new one is installed all the same.
        Case c(root, L"resto");
        InUse other;
        std::string error;
        try {
            installPackage(c.stage, c.dest, [&](const std::string& l) {
                if (l == "kept: logs") other.open(c.aside().at(0) / L"data" / L"disc.index");
            }, 1ms);
        } catch (const std::exception& e) { error = e.what(); }
        check(error.empty(), "leftovers in use: " + error);
        c.updated("leftovers in use");
    }
    {
        // Stopped between the two renames, as 0.15.0 leaves it when the swap fails: the game returns.
        Case c(root, L"interrompida");
        const auto before = tree(c.dest);
        fs::rename(c.dest, c.out / L"Illbleed.old-17668000000000000");
        recoverInstallation(c.dest, c.log);
        check(tree(c.dest) == before && c.aside().empty(), "interrupted before the swap: the game returns, with everything");
        check(c.install().empty(), "interrupted before the swap: then it updates");
        c.updated("interrupted before the swap");
    }
    {
        // Stopped after the swap, and the new game was already played: nothing of either side is lost.
        Case c(root, L"interrompida depois");
        const fs::path old = c.out / L"Illbleed.old-17668000000000000";
        fs::rename(c.dest, old);
        fs::rename(c.stage, c.dest);
        write(c.dest / L"logs" / L"illbleed.log", "newer");
        write(c.dest / L"bugs" / L"bug-20261228-090909" / L"relatorio.txt", "later");
        const auto mods = tree(old / L"mods"), bug = tree(old / L"bugs" / L"bug-20261227-101010");
        recoverInstallation(c.dest, c.log);
        check(tree(c.dest / L"mods") == mods, "interrupted after the swap: the texture packs follow");
        check(tree(c.dest / L"bugs" / L"bug-20261227-101010") == bug &&
                  read(c.dest / L"bugs" / L"bug-20261228-090909" / L"relatorio.txt") == "later", "the recordings of both are together");
        check(read(c.dest / L"logs" / L"illbleed.log") == "newer" && read(old / L"logs" / L"illbleed.log") == "log\r\n",
              "a name taken on both sides stays on both");
        check(fs::exists(old / L"save" / L"vmu_a1.sav"), "and what was left is not deleted");
    }
    {
        // mods\ as a link to a folder of another place: the link stays, and what it points to is not touched.
        Case c(root, L"atalho");
        const fs::path elsewhere = c.out / L"outro lugar";
        fs::rename(c.dest / L"mods", elsewhere);
        const auto packs = tree(elsewhere);
        const std::wstring line = L"cmd /d /c \"mklink /J \"" + (c.dest / L"mods").wstring() + L"\" \"" + elsewhere.wstring() + L"\" >nul\"";
        check(_wsystem(line.c_str()) == 0, "the test makes a junction");
        const auto error = c.install();
        check(error.empty() && fs::symlink_status(c.dest / L"mods").type() == fs::file_type::junction &&
                  tree(elsewhere) == packs && tree(c.dest / L"mods") == packs, "a linked mods folder: " + error);
        fs::remove(c.dest / L"mods"); // the link
    }
    {
        Case c(root, L"outra pasta");
        fs::remove(c.dest / L"Illbleed.exe");
        const auto before = tree(c.dest);
        check(has(c.install(), "refusing") && tree(c.dest) == before, "a folder that is not a game is not replaced");
    }
    if (failures) return 1;
    fs::remove_all(root);
    std::cout << "install package ok\n";
    return 0;
}

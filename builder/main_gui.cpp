// SPDX-License-Identifier: MIT
// Illbleed-Recompiler.exe: the screen of the Builder (same pipeline as
// ib-builder). Fields: language, disc image, install folder, edition, game language, portable mode
// (saves next to the game) and the portable compiler; buttons Recompile,
// Cancel, Open folder, Play and Help. Progress by translated step names;
// failures as plain messages, with the technical detail in builder.log.
// Keys: Enter recompiles, Esc cancels or closes, F1 opens the help.
// Command line (tests): --idioma pt-BR|en-US, --disc FILE, --out FOLDER, --edicao original|remastered,
// --idioma-jogo TAG (of the game's texts), --portatil, --auto,
// --kit DIR, --recomp EXE (outside the package folder).
#include "builder_core.hpp"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
namespace {

// ---- Text catalog ----
enum class Lang { Pt, En };
Lang lang = Lang::En;
struct Entry { const wchar_t* pt; const wchar_t* en; };
const std::map<std::string, Entry> kText = {
    {"title", {L"Illbleed Recompiler", L"Illbleed Recompiler"}},
    {"intro", {L"Cria uma versão nativa de Illbleed para Windows a partir do SEU disco (edição USA, imagem .gdi ou .chd).",
               L"Builds a native Windows version of Illbleed from YOUR disc (USA edition, .gdi or .chd image)."}},
    {"language", {L"Idioma", L"Language"}},
    {"disc", {L"Imagem do disco", L"Disc image"}},
    {"folder", {L"Pasta de instalação", L"Install folder"}},
    {"edition", {L"Edição", L"Edition"}},
    {"edition.original", {L"Original: como no Dreamcast", L"Original: as on the Dreamcast"}},
    {"edition.remastered", {L"Remastered: imagem melhor já ligada", L"Remastered: better picture already on"}},
    {"edition.note", {L"O jogo e os saves são os mesmos nas duas. Tudo pode ser mudado no menu do jogo.",
                      L"The game and the saves are the same in both. Everything can be changed in the game's menu."}},
    {"game", {L"Idioma do jogo", L"Game language"}},
    {"game.unreviewed", {L" (não revisada por falante nativo)", L" (not reviewed by a native speaker)"}},
    {"game.missing", {L" (sem o pacote: em inglês)", L" (no pack: in English)"}},
    {"game.none", {L"Este pacote ainda não traz outros idiomas: o jogo fica em inglês.",
                   L"This package has no other languages yet: the game is in English."}},
    {"game.note", {L"Os saves servem em qualquer idioma. Dá para trocar no menu do jogo.",
                   L"Saves work in any language. It can be changed in the game's menu."}},
    {"browse", {L"Procurar...", L"Browse..."}},
    {"portable", {L"Modo portátil: saves na pasta do jogo", L"Portable mode: saves in the game folder"}},
    {"saves.portable", {L"Os saves ficam em: ", L"Saves go to: "}},
    {"saves.documents", {L"Os saves ficam em: Documentos\\DC-Recomp\\Illbleed\\saves",
                         L"Saves go to: Documents\\DC-Recomp\\Illbleed\\saves"}},
    {"compiler", {L"Usar o compilador portátil (baixa Zig, CMake e Ninja, cerca de 125 MB)",
                  L"Use the portable compiler (downloads Zig, CMake and Ninja, about 125 MB)"}},
    {"compiler.vs", {L"Visual Studio encontrado: o compilador portátil é opcional.",
                     L"Visual Studio found: the portable compiler is optional."}},
    {"compiler.novs", {L"Visual Studio não encontrado: use o compilador portátil.",
                       L"Visual Studio not found: use the portable compiler."}},
    {"recompile", {L"Recompilar", L"Recompile"}},
    {"cancel", {L"Cancelar", L"Cancel"}},
    {"open", {L"Abrir pasta", L"Open folder"}},
    {"play", {L"Jogar", L"Play"}},
    {"help", {L"Ajuda", L"Help"}},
    {"details", {L"Detalhes para diagnóstico", L"Details for diagnosis"}},
    {"ready", {L"Pronto para recompilar.", L"Ready to recompile."}},
    {"step.validate", {L"Conferindo os arquivos", L"Checking the inputs"}},
    {"step.toolchain", {L"Preparando o compilador", L"Preparing the compiler"}},
    {"step.disc", {L"Lendo o disco", L"Reading the disc"}},
    {"step.identity", {L"Conferindo a edição do jogo", L"Checking the game edition"}},
    {"step.extract", {L"Extraindo os arquivos do jogo", L"Extracting the game files"}},
    {"step.recompile", {L"Traduzindo o jogo para C++", L"Translating the game to C++"}},
    {"step.configure", {L"Preparando a compilação", L"Preparing the build"}},
    {"step.compile", {L"Compilando o jogo", L"Compiling the game"}},
    {"step.package", {L"Empacotando", L"Packaging"}},
    {"step.verify", {L"Testando o jogo", L"Testing the game"}},
    {"step.install", {L"Instalando", L"Installing"}},
    {"step.done", {L"Concluído", L"Done"}},
    {"done", {L"Illbleed foi instalado em:\n", L"Illbleed was installed in:\n"}},
    {"cancelled", {L"Recompilação cancelada. A instalação anterior não foi alterada.",
                   L"Recompilation cancelled. The previous installation was not changed."}},
    {"err.disc", {L"Não foi possível usar a imagem do disco. Confira se é a edição USA de Illbleed em .gdi ou .chd e se o arquivo está completo.",
                  L"The disc image could not be used. Check that it is the USA edition of Illbleed as .gdi or .chd and that the file is complete."}},
    {"err.toolchain", {L"Nenhum compilador disponível. Marque \"Usar o compilador portátil\" ou instale o Visual Studio com \"Desenvolvimento para desktop com C++\". Se o download falhou, confira a internet.",
                       L"No compiler available. Tick \"Use the portable compiler\" or install Visual Studio with \"Desktop development with C++\". If the download failed, check the internet connection."}},
    {"err.compile", {L"A compilação do jogo falhou.", L"Compiling the game failed."}},
    {"err.chdman", {L"Falta o chdman.exe ao lado do Illbleed-Recompiler.exe (ele lê imagens .chd). Use o pacote completo do Recompiler ou uma imagem .gdi.",
                    L"chdman.exe is missing next to Illbleed-Recompiler.exe (it reads .chd images). Use the complete Recompiler package or a .gdi image."}},
    {"err.verify", {L"O jogo compilado não passou no teste de imagem e som.", L"The compiled game did not pass the picture and sound test."}},
    {"err.install", {L"Não foi possível instalar na pasta escolhida. Feche o jogo e qualquer janela aberta na pasta dele, confira as permissões e o espaço livre e tente de novo. Seus arquivos não foram apagados.",
                     L"The game could not be installed in the chosen folder. Close the game and any window open in its folder, check permissions and free space, and try again. None of your files were deleted."}},
    {"err.detail", {L"\n\nDetalhes para diagnóstico: ", L"\n\nDetails for diagnosis: "}},
    {"need.disc", {L"Escolha a imagem do disco.", L"Choose the disc image."}},
    {"need.folder", {L"Escolha a pasta de instalação.", L"Choose the install folder."}},
    {"existing", {L"Já existe uma instalação nesta pasta. Ela será substituída; os saves, os controles, as configurações, os pacotes de texturas (mods) e de idioma, as gravações do F5 (bugs) e os logs são mantidos. Continuar?",
                  L"There is an installation in this folder. It will be replaced; saves, controls, settings, texture packs (mods), language packs, F5 recordings (bugs) and logs are kept. Continue?"}},
    {"helptext", {L"1. Escolha a imagem do SEU disco de Illbleed (edição USA, .gdi ou .chd).\n"
                  L"2. Escolha a pasta de instalação. O jogo fica em <pasta>\\Illbleed.\n"
                  L"3. Clique em Recompilar. O programa confere a edição, traduz o jogo para C++, compila, testa e instala.\n\n"
                  L"Sem o Visual Studio, marque o compilador portátil (o download é feito uma vez).\n"
                  L"No jogo: Esc ou F10 abre as configurações, Alt+Enter alterna a tela cheia.\n"
                  L"Não distribua a pasta instalada: os arquivos em data\\ vêm do seu disco.",
                  L"1. Choose the image of YOUR Illbleed disc (USA edition, .gdi or .chd).\n"
                  L"2. Choose the install folder. The game goes to <folder>\\Illbleed.\n"
                  L"3. Click Recompile. The program checks the edition, translates the game to C++, compiles, tests and installs it.\n\n"
                  L"Without Visual Studio, tick the portable compiler (downloaded once).\n"
                  L"In the game: Esc or F10 opens the settings, Alt+Enter toggles fullscreen.\n"
                  L"Do not share the installed folder: the files in data\\ come from your disc."}},
};
std::wstring T(const std::string& key) {
    auto it = kText.find(key);
    if (it == kText.end()) return std::wstring(key.begin(), key.end());
    return lang == Lang::Pt ? it->second.pt : it->second.en;
}

std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

// ---- Preferences (%LOCALAPPDATA%\IllbleedRecomp\recompiler.ini) ----
fs::path preferencesFile() {
    wchar_t value[MAX_PATH * 2];
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", value, DWORD(std::size(value)))) return {};
    return fs::path(value) / L"IllbleedRecomp" / L"recompiler.ini";
}
std::map<std::wstring, std::wstring> loadPreferences() {
    std::map<std::wstring, std::wstring> p;
    std::wifstream in(preferencesFile());
    std::wstring line;
    while (std::getline(in, line)) {
        const size_t eq = line.find(L'=');
        if (eq != std::wstring::npos) p[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return p;
}
void savePreferences(const std::map<std::wstring, std::wstring>& p) {
    const fs::path file = preferencesFile();
    if (file.empty()) return;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    std::wofstream out(file, std::ios::trunc);
    for (const auto& [k, v] : p) out << k << L'=' << v << L'\n';
}

bool visualStudioPresent() {
    wchar_t programs[MAX_PATH];
    if (!GetEnvironmentVariableW(L"ProgramFiles(x86)", programs, MAX_PATH)) return false;
    return fs::exists(fs::path(programs) / L"Microsoft Visual Studio" / L"Installer" / L"vswhere.exe");
}

// ---- Window state ----
constexpr UINT kLogMessage = WM_APP + 1, kProgressMessage = WM_APP + 2, kDoneMessage = WM_APP + 3;
enum Id {
    IdLanguage = 100, IdDisc, IdDiscBrowse, IdFolder, IdFolderBrowse, IdPortable, IdCompiler, IdRecompile, IdCancel,
    IdOpen, IdPlay, IdHelp, IdEdition, IdGame
};
HWND window, intro, languageLabel, language, discLabel, disc, discBrowse, folderLabel, folder, folderBrowse, editionLabel, edition,
    editionNote, gameLabel, game, gameNote, portable, savesNote, compiler, compilerNote, stepLabel, progress, recompile, cancelButton, openButton, playButton, helpButton,
    detailsLabel, logBox;
HFONT font;
std::vector<ib::native::Language> gameLanguages; // the lines of the game language list
std::mutex pendingMutex;
std::vector<std::wstring> pendingLines;
std::atomic<bool> cancelFlag{false};
std::thread worker;
bool running = false;
ib::builder::Step currentStep = ib::builder::Step::Validate;
double currentShare = 0;
ib::builder::Result finalResult;
bool autoStart = false;
fs::path argKit, argRecomp; // development: a kit and a translator outside the package

std::wstring textOf(HWND h) {
    std::wstring s(size_t(GetWindowTextLengthW(h)) + 1, L'\0');
    GetWindowTextW(h, s.data(), int(s.size()));
    s.resize(wcslen(s.c_str()));
    return s;
}

std::wstring stepText(ib::builder::Step s) { return T(std::string("step.") + ib::builder::stepName(s)); }

fs::path installedExe() {
    const std::wstring out = textOf(folder);
    if (out.empty()) return {};
    return fs::path(out) / L"Illbleed" / L"Illbleed.exe";
}

void updateNotes() {
    const bool isPortable = SendMessageW(portable, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const std::wstring out = textOf(folder);
    SetWindowTextW(savesNote, isPortable ? (T("saves.portable") + (fs::path(out) / L"Illbleed" / L"save").wstring()).c_str()
                                         : T("saves.documents").c_str());
    SetWindowTextW(compilerNote, (visualStudioPresent() ? T("compiler.vs") : T("compiler.novs")).c_str());
    const bool installed = !installedExe().empty() && fs::exists(installedExe());
    EnableWindow(playButton, installed && !running);
    EnableWindow(openButton, !out.empty() && fs::exists(out));
    EnableWindow(recompile, !running);
    EnableWindow(cancelButton, running);
    for (HWND h : {language, disc, discBrowse, folder, folderBrowse, edition, portable, compiler}) EnableWindow(h, !running);
    EnableWindow(game, !running && gameLanguages.size() > 1);
}

void fillEditions() {
    const LRESULT chosen = SendMessageW(edition, CB_GETCURSEL, 0, 0);
    SendMessageW(edition, CB_RESETCONTENT, 0, 0);
    for (const char* key : {"edition.original", "edition.remastered"}) SendMessageW(edition, CB_ADDSTRING, 0, LPARAM(T(key).c_str()));
    SendMessageW(edition, CB_SETCURSEL, chosen == CB_ERR ? 0 : WPARAM(chosen), 0);
}

// Over an installation, the list starts with its edition.
void showInstalledEdition() {
    if (installedExe().empty() || !fs::exists(installedExe())) return;
    const bool remastered = ib::native::Installation::load(installedExe().parent_path()).edition == ib::native::Edition::Remastered;
    SendMessageW(edition, CB_SETCURSEL, remastered ? 1 : 0, 0);
}

ib::native::Language chosenLanguage() {
    const LRESULT row = SendMessageW(game, CB_GETCURSEL, 0, 0);
    return row >= 0 && size_t(row) < gameLanguages.size() ? gameLanguages[size_t(row)] : ib::native::Language::English;
}

// English, the packs of the kit and of the installation, and the choice when its pack is not there.
void fillLanguages(ib::native::Language chosen) {
    using ib::native::Language;
    const auto packs = ib::builder::languagePacksFor(argKit, installedExe().empty() ? fs::path() : installedExe().parent_path());
    gameLanguages.clear();
    SendMessageW(game, CB_RESETCONTENT, 0, 0);
    for (const auto& info : ib::native::languages()) {
        const auto pack = std::find_if(packs.begin(), packs.end(), [&](const auto& p) { return p.language == info.language; });
        if (pack == packs.end() && info.language != Language::English && info.language != chosen) continue;
        std::wstring name = lang == Lang::Pt ? info.pt : info.en;
        if (info.language != Language::English) name += pack == packs.end() ? T("game.missing") : pack->reviewed ? L"" : T("game.unreviewed");
        gameLanguages.push_back(info.language);
        SendMessageW(game, CB_ADDSTRING, 0, LPARAM(name.c_str()));
        if (info.language == chosen) SendMessageW(game, CB_SETCURSEL, gameLanguages.size() - 1, 0);
    }
    SetWindowTextW(gameNote, T(packs.empty() ? "game.none" : "game.note").c_str());
    EnableWindow(game, !running && gameLanguages.size() > 1);
}

// Over an installation, the list starts with its language.
void showInstalledLanguage() {
    if (installedExe().empty() || !fs::exists(installedExe())) {
        const auto packs = ib::builder::languagePacksFor(argKit, {});
        return fillLanguages(ib::builder::defaultGameLanguage(GetUserDefaultUILanguage(), packs));
    }
    ib::native::GameSettings now;
    now.load(installedExe().parent_path() / L"configuracoes.toml");
    fillLanguages(now.language);
}

void retranslate() {
    SetWindowTextW(window, T("title").c_str());
    SetWindowTextW(intro, T("intro").c_str());
    SetWindowTextW(languageLabel, T("language").c_str());
    SetWindowTextW(discLabel, T("disc").c_str());
    SetWindowTextW(folderLabel, T("folder").c_str());
    SetWindowTextW(editionLabel, T("edition").c_str());
    SetWindowTextW(editionNote, T("edition.note").c_str());
    fillEditions();
    SetWindowTextW(gameLabel, T("game").c_str());
    fillLanguages(chosenLanguage());
    SetWindowTextW(discBrowse, T("browse").c_str());
    SetWindowTextW(folderBrowse, T("browse").c_str());
    SetWindowTextW(portable, T("portable").c_str());
    SetWindowTextW(compiler, T("compiler").c_str());
    SetWindowTextW(recompile, T("recompile").c_str());
    SetWindowTextW(cancelButton, T("cancel").c_str());
    SetWindowTextW(openButton, T("open").c_str());
    SetWindowTextW(playButton, T("play").c_str());
    SetWindowTextW(helpButton, T("help").c_str());
    SetWindowTextW(detailsLabel, T("details").c_str());
    SetWindowTextW(stepLabel, running ? stepText(currentStep).c_str() : T("ready").c_str());
    updateNotes();
}

std::wstring pick(bool pickFolder, const std::wstring& title) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return {};
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (pickFolder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    dialog->SetTitle(title.c_str());
    if (!pickFolder) {
        const COMDLG_FILTERSPEC types[] = {{L"Dreamcast (GDI, CHD)", L"*.gdi;*.chd"}};
        dialog->SetFileTypes(1, types);
    }
    std::wstring chosen;
    if (SUCCEEDED(dialog->Show(window))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) { chosen = path; CoTaskMemFree(path); }
            item->Release();
        }
    }
    dialog->Release();
    return chosen;
}

void appendLog(const std::wstring& line) {
    const int length = GetWindowTextLengthW(logBox);
    SendMessageW(logBox, EM_SETSEL, length, length);
    SendMessageW(logBox, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>((line + L"\r\n").c_str()));
}

std::wstring failureMessage(const ib::builder::Result& r) {
    using S = ib::builder::Step;
    std::string key = "err.compile";
    switch (r.failedStep) {
    case S::Validate: case S::Disc: case S::Identity: case S::Extract: key = "err.disc"; break;
    case S::Toolchain: key = "err.toolchain"; break;
    case S::Recompile: case S::Configure: case S::Compile: key = "err.compile"; break;
    case S::Package: case S::Verify: key = "err.verify"; break;
    case S::Install: key = "err.install"; break;
    default: break;
    }
    if (r.error.find("chdman") != std::string::npos) key = "err.chdman";
    const fs::path log = fs::path(textOf(folder)) / L".ib-build" / L"builder.log";
    return T(key) + T("err.detail") + widen(r.error) + L"\n" + log.wstring();
}

void startBuild() {
    if (running) return;
    ib::builder::Request request;
    request.disc = textOf(disc);
    request.outDir = textOf(folder);
    if (request.disc.empty() || !fs::exists(request.disc)) { MessageBoxW(window, T("need.disc").c_str(), T("title").c_str(), MB_ICONWARNING); return; }
    if (request.outDir.empty()) { MessageBoxW(window, T("need.folder").c_str(), T("title").c_str(), MB_ICONWARNING); return; }
    if (fs::exists(installedExe()) && !autoStart &&
        MessageBoxW(window, T("existing").c_str(), T("title").c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    request.saves = SendMessageW(portable, BM_GETCHECK, 0, 0) == BST_CHECKED ? ib::builder::Request::Saves::Install
                                                                            : ib::builder::Request::Saves::Documents;
    request.edition = SendMessageW(edition, CB_GETCURSEL, 0, 0) == 1 ? ib::builder::Request::Edition::Remastered
                                                                     : ib::builder::Request::Edition::Original;
    request.language = chosenLanguage();
    request.portableCompiler = SendMessageW(compiler, BM_GETCHECK, 0, 0) == BST_CHECKED;
    request.cancel = &cancelFlag;
    request.kitDir = argKit;
    request.recomp = argRecomp;
    auto prefs = loadPreferences();
    prefs[L"disc"] = request.disc.wstring();
    prefs[L"folder"] = request.outDir.wstring();
    prefs[L"portable"] = request.saves == ib::builder::Request::Saves::Install ? L"1" : L"0";
    prefs[L"compiler"] = request.portableCompiler ? L"1" : L"0";
    savePreferences(prefs);
    cancelFlag = false;
    running = true;
    currentShare = 0;
    SendMessageW(progress, PBM_SETPOS, 0, 0);
    SetWindowTextW(logBox, L"");
    updateNotes();
    if (worker.joinable()) worker.join();
    worker = std::thread([request] {
        ib::builder::Callbacks cb;
        cb.step = [](ib::builder::Step s) { PostMessageW(window, kProgressMessage, WPARAM(s), LPARAM(-1)); };
        cb.progress = [](double share) { PostMessageW(window, kProgressMessage, WPARAM(-1), LPARAM(share * 1000)); };
        cb.log = [](const std::string& line) {
            { std::lock_guard lock(pendingMutex); pendingLines.push_back(widen(line)); }
            PostMessageW(window, kLogMessage, 0, 0);
        };
        finalResult = ib::builder::build(request, cb);
        PostMessageW(window, kDoneMessage, 0, 0);
    });
}

void layout(int w, int h) {
    const int m = 12, row = 26, labelW = 150, browseW = 110;
    int y = m;
    MoveWindow(intro, m, y, w - 2 * m, 36, TRUE); y += 42;
    MoveWindow(languageLabel, m, y + 4, labelW, 20, TRUE);
    MoveWindow(language, m + labelW, y, 220, 200, TRUE); y += row + 8;
    MoveWindow(discLabel, m, y + 4, labelW, 20, TRUE);
    MoveWindow(disc, m + labelW, y, w - 3 * m - labelW - browseW, 24, TRUE);
    MoveWindow(discBrowse, w - m - browseW, y, browseW, 24, TRUE); y += row + 6;
    MoveWindow(folderLabel, m, y + 4, labelW, 20, TRUE);
    MoveWindow(folder, m + labelW, y, w - 3 * m - labelW - browseW, 24, TRUE);
    MoveWindow(folderBrowse, w - m - browseW, y, browseW, 24, TRUE); y += row + 6;
    MoveWindow(editionLabel, m, y + 4, labelW, 20, TRUE);
    MoveWindow(edition, m + labelW, y, w - 3 * m - labelW - browseW, 200, TRUE); y += row + 2;
    MoveWindow(editionNote, m + labelW, y, w - 2 * m - labelW, 20, TRUE); y += 28;
    MoveWindow(gameLabel, m, y + 4, labelW, 20, TRUE);
    MoveWindow(game, m + labelW, y, w - 3 * m - labelW - browseW, 220, TRUE); y += row + 2;
    MoveWindow(gameNote, m + labelW, y, w - 2 * m - labelW, 20, TRUE); y += 28;
    MoveWindow(portable, m, y, w - 2 * m, 22, TRUE); y += 22;
    MoveWindow(savesNote, m + 18, y, w - 2 * m - 18, 20, TRUE); y += 26;
    MoveWindow(compiler, m, y, w - 2 * m, 22, TRUE); y += 22;
    MoveWindow(compilerNote, m + 18, y, w - 2 * m - 18, 20, TRUE); y += 30;
    const int bw = 120, gap = 8;
    int x = m;
    for (HWND b : {recompile, cancelButton, openButton, playButton}) { MoveWindow(b, x, y, bw, 30, TRUE); x += bw + gap; }
    MoveWindow(helpButton, w - m - 90, y, 90, 30, TRUE); y += 40;
    MoveWindow(stepLabel, m, y, w - 2 * m, 20, TRUE); y += 22;
    MoveWindow(progress, m, y, w - 2 * m, 18, TRUE); y += 28;
    MoveWindow(detailsLabel, m, y, w - 2 * m, 18, TRUE); y += 20;
    MoveWindow(logBox, m, y, w - 2 * m, std::max(40, h - y - m), TRUE);
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IdLanguage:
            if (HIWORD(wParam) == CBN_SELCHANGE) {
                lang = SendMessageW(language, CB_GETCURSEL, 0, 0) == 0 ? Lang::Pt : Lang::En;
                auto prefs = loadPreferences();
                prefs[L"language"] = lang == Lang::Pt ? L"pt-BR" : L"en-US";
                savePreferences(prefs);
                retranslate();
            }
            return 0;
        case IdDiscBrowse:
            if (auto p = pick(false, T("disc")); !p.empty()) SetWindowTextW(disc, p.c_str());
            return 0;
        case IdFolderBrowse:
            if (auto p = pick(true, T("folder")); !p.empty()) { SetWindowTextW(folder, p.c_str()); updateNotes(); }
            return 0;
        case IdFolder:
            if (HIWORD(wParam) == EN_CHANGE) { updateNotes(); showInstalledEdition(); showInstalledLanguage(); }
            return 0;
        case IdPortable:
            updateNotes();
            return 0;
        case IdRecompile: case IDOK:
            startBuild();
            return 0;
        case IdCancel: case IDCANCEL:
            if (running) cancelFlag = true;
            else if (LOWORD(wParam) == IDCANCEL) DestroyWindow(hwnd);
            return 0;
        case IdOpen:
            ShellExecuteW(nullptr, L"open", textOf(folder).c_str(), nullptr, nullptr, SW_SHOW);
            return 0;
        case IdPlay:
            if (fs::exists(installedExe()))
                ShellExecuteW(nullptr, L"open", installedExe().c_str(), nullptr, installedExe().parent_path().c_str(), SW_SHOW);
            return 0;
        case IdHelp:
            MessageBoxW(hwnd, T("helptext").c_str(), T("help").c_str(), MB_OK | MB_ICONINFORMATION);
            return 0;
        }
        break;
    case kLogMessage: {
        std::vector<std::wstring> lines;
        { std::lock_guard lock(pendingMutex); lines.swap(pendingLines); }
        for (const auto& l : lines) appendLog(l);
        return 0;
    }
    case kProgressMessage:
        if (lParam == -1) {
            currentStep = static_cast<ib::builder::Step>(wParam);
            SetWindowTextW(stepLabel, stepText(currentStep).c_str());
        } else {
            SendMessageW(progress, PBM_SETPOS, WPARAM(lParam), 0);
        }
        return 0;
    case kDoneMessage:
        running = false;
        updateNotes();
        if (finalResult.ok) {
            SendMessageW(progress, PBM_SETPOS, 1000, 0);
            SetWindowTextW(stepLabel, stepText(ib::builder::Step::Done).c_str());
            if (!autoStart)
                MessageBoxW(hwnd, (T("done") + finalResult.installed.parent_path().wstring()).c_str(), T("title").c_str(),
                            MB_OK | MB_ICONINFORMATION);
        } else if (finalResult.cancelled) {
            SetWindowTextW(stepLabel, T("cancelled").c_str());
            if (!autoStart) MessageBoxW(hwnd, T("cancelled").c_str(), T("title").c_str(), MB_OK | MB_ICONINFORMATION);
        } else {
            SetWindowTextW(stepLabel, (stepText(finalResult.failedStep) + L": " + widen(finalResult.error)).c_str());
            if (!autoStart) MessageBoxW(hwnd, failureMessage(finalResult).c_str(), T("title").c_str(), MB_OK | MB_ICONERROR);
        }
        if (autoStart) DestroyWindow(hwnd);
        return 0;
    case WM_SIZE:
        layout(LOWORD(lParam), HIWORD(lParam));
        return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lParam)->ptMinTrackSize = {700, 676};
        return 0;
    case WM_CLOSE:
        if (running) { cancelFlag = true; return 0; } // closes after the cancel completes
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

HWND control(const wchar_t* cls, DWORD style, int id = 0) {
    HWND h = CreateWindowExW(0, cls, L"", WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, window,
                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(h, WM_SETFONT, WPARAM(font), TRUE);
    return h;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    auto prefs = loadPreferences();
    // Language: saved choice, else the Windows UI language (Portuguese -> pt-BR), else English.
    std::wstring code = prefs.count(L"language") ? prefs[L"language"] : L"";
    if (code.empty()) code = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE ? L"pt-BR" : L"en-US";
    std::wstring argDisc, argFolder, argEdition, argLanguage;
    bool argPortable = false;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--idioma" && i + 1 < argc) code = argv[++i];
        else if (a == L"--disc" && i + 1 < argc) argDisc = argv[++i];
        else if (a == L"--out" && i + 1 < argc) argFolder = argv[++i];
        else if (a == L"--edicao" && i + 1 < argc) argEdition = argv[++i];
        else if (a == L"--idioma-jogo" && i + 1 < argc) argLanguage = argv[++i];
        else if (a == L"--kit" && i + 1 < argc) argKit = argv[++i];
        else if (a == L"--recomp" && i + 1 < argc) argRecomp = argv[++i];
        else if (a == L"--portatil") argPortable = true;
        else if (a == L"--auto") autoStart = true;
    }
    LocalFree(argv);
    lang = code.rfind(L"pt", 0) == 0 ? Lang::Pt : Lang::En;

    NONCLIENTMETRICSW metrics{sizeof(metrics)};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0);
    font = CreateFontIndirectW(&metrics.lfMessageFont);
    WNDCLASSW cls{};
    cls.lpfnWndProc = windowProc;
    cls.hInstance = instance;
    cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
    cls.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    cls.lpszClassName = L"IllbleedRecompiler";
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1)); // app/res/program.rc.in
    RegisterClassW(&cls);
    window = CreateWindowW(cls.lpszClassName, L"Illbleed Recompiler", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           760, 756, nullptr, nullptr, instance, nullptr);
    intro = control(L"STATIC", 0);
    languageLabel = control(L"STATIC", 0);
    language = control(L"COMBOBOX", CBS_DROPDOWNLIST | WS_TABSTOP, IdLanguage);
    SendMessageW(language, CB_ADDSTRING, 0, LPARAM(L"Português (Brasil)"));
    SendMessageW(language, CB_ADDSTRING, 0, LPARAM(L"English"));
    SendMessageW(language, CB_SETCURSEL, lang == Lang::Pt ? 0 : 1, 0);
    discLabel = control(L"STATIC", 0);
    disc = control(L"EDIT", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, IdDisc);
    discBrowse = control(L"BUTTON", BS_PUSHBUTTON | WS_TABSTOP, IdDiscBrowse);
    folderLabel = control(L"STATIC", 0);
    folder = control(L"EDIT", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, IdFolder);
    folderBrowse = control(L"BUTTON", BS_PUSHBUTTON | WS_TABSTOP, IdFolderBrowse);
    editionLabel = control(L"STATIC", 0);
    edition = control(L"COMBOBOX", CBS_DROPDOWNLIST | WS_TABSTOP, IdEdition);
    editionNote = control(L"STATIC", 0);
    gameLabel = control(L"STATIC", 0);
    game = control(L"COMBOBOX", CBS_DROPDOWNLIST | WS_TABSTOP, IdGame);
    gameNote = control(L"STATIC", 0);
    portable = control(L"BUTTON", BS_AUTOCHECKBOX | WS_TABSTOP, IdPortable);
    savesNote = control(L"STATIC", 0);
    compiler = control(L"BUTTON", BS_AUTOCHECKBOX | WS_TABSTOP, IdCompiler);
    compilerNote = control(L"STATIC", 0);
    recompile = control(L"BUTTON", BS_DEFPUSHBUTTON | WS_TABSTOP, IdRecompile);
    cancelButton = control(L"BUTTON", BS_PUSHBUTTON | WS_TABSTOP, IdCancel);
    openButton = control(L"BUTTON", BS_PUSHBUTTON | WS_TABSTOP, IdOpen);
    playButton = control(L"BUTTON", BS_PUSHBUTTON | WS_TABSTOP, IdPlay);
    helpButton = control(L"BUTTON", BS_PUSHBUTTON | WS_TABSTOP, IdHelp);
    stepLabel = control(L"STATIC", 0);
    progress = control(PROGRESS_CLASSW, 0);
    SendMessageW(progress, PBM_SETRANGE32, 0, 1000);
    detailsLabel = control(L"STATIC", 0);
    logBox = control(L"EDIT", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL);
    SendMessageW(logBox, EM_SETLIMITTEXT, 0, 0);

    // Fields: command line, else the last run, else a folder under the user profile.
    std::wstring defaultFolder;
    {
        PWSTR profile = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &profile))) {
            defaultFolder = (fs::path(profile) / L"Jogos").wstring();
            CoTaskMemFree(profile);
        }
    }
    SetWindowTextW(disc, (!argDisc.empty() ? argDisc : prefs.count(L"disc") ? prefs[L"disc"] : L"").c_str());
    SetWindowTextW(folder, (!argFolder.empty() ? argFolder : prefs.count(L"folder") ? prefs[L"folder"] : defaultFolder).c_str());
    SendMessageW(portable, BM_SETCHECK, (argPortable || prefs[L"portable"] == L"1") ? BST_CHECKED : BST_UNCHECKED, 0);
    const bool compilerDefault = prefs.count(L"compiler") ? prefs[L"compiler"] == L"1" : !visualStudioPresent();
    SendMessageW(compiler, BM_SETCHECK, compilerDefault ? BST_CHECKED : BST_UNCHECKED, 0);
    retranslate();
    showInstalledEdition();
    showInstalledLanguage();
    if (!argLanguage.empty()) {
        std::string tag;
        for (wchar_t c : argLanguage) tag += c < 128 ? char(c) : '?';
        if (const auto asked = ib::native::languageOf(tag)) fillLanguages(*asked);
    }
    if (!argEdition.empty()) SendMessageW(edition, CB_SETCURSEL, argEdition == L"remastered" ? 1 : 0, 0);
    ShowWindow(window, show);
    RECT area;
    GetClientRect(window, &area);
    layout(area.right, area.bottom);
    if (autoStart) startBuild();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_F1) { SendMessageW(window, WM_COMMAND, IdHelp, 0); continue; }
        if (IsDialogMessageW(window, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (worker.joinable()) worker.join();
    DeleteObject(font);
    CoUninitialize();
    return finalResult.ok ? 0 : 1;
}

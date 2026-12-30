// SPDX-License-Identifier: MIT
// Illbleed.exe: the installed game. The recompiled C++ runs on the hybrid
// boot (legacy hardware providers) from the disc tracks installed next to the
// executable. Keyboard: Enter = Start, Z = A, X = B, A = X, S = Y,
// arrows = analog stick, I/J/K/L = directional pad, Esc, F1 or F10 = menu,
// F5 = start and end a diagnostic recording (bugs\bug-<time>).
// Illbleed.exe --gravar FOLDER plays and records the session there, with its own
// saves; Illbleed.exe --reproduzir FOLDER plays it again without a window and
// says whether it was the same game (IB16.0). Illbleed.exe --campanha opens the
// monitor of the recorded campaign (--teste: a test one; --pasta FOLDER: where the
// campaigns are), and --verificar-campanha FOLDER checks one without a window (IB16.1).
// Illbleed.exe --assistir FOLDER shows a recorded session again, with picture and sound,
// and writes nothing (IB16.2); --a-partir MINUTES goes there first, without picture.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include "ib/port/file_disc.hpp"
#include "ib/port/providers.hpp"
#include "ib/input_map.hpp"
#include "ib/game_settings.hpp"
#include "ib/game_text.hpp"
#include "ib/options_line.hpp"
#include "ib/play_log.hpp"
#include "ib/texture_packs.hpp"
#include "ib/picture_area.hpp"
#include "ib/save_store.hpp"
#include "ib/version_notice.hpp"
#ifdef IB_HAS_SDL3
#include "ib/sdl_audio.hpp"
#include "ib/sdl_gamepads.hpp"
#endif
#include "system/aica/sound_driver.hpp"
#include "system/machine/hybrid_machine.hpp"
#include "system/machine/session_run.hpp"
#include "system/sdk/sdk_us.hpp"
#include "sh4/image.hpp"
#ifdef IB_HAS_VULKAN
#include "ib/vulkan_backend.hpp"
#include "ib/vulkan_present.hpp"
#endif
#include "system/pvr/pvr_render.hpp"
#include "system/pvr/wide_picture.hpp"
#include "bug_recorder.hpp"
#include "campaign_window.hpp"
#include "settings_menu.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {
constexpr int kWidth = 640, kHeight = 480;
std::array<bool, 256> keys{};
std::vector<uint32_t> screen(size_t(kWidth) * kHeight, 0);
int screenWidth = kWidth, screenHeight = kHeight;
bool running = true;
// Keys pressed since the last field (menu navigation and rebinding).
std::vector<UINT> keyPresses;
// The displayed field as RGBA (byte order R, G, B, A) for the Vulkan presenter.
std::vector<uint32_t> frameRgba;
bool stretchPicture = false;  // [tela] proporcao, for the GDI painting
bool wideWindow = false;      // the same: the window is made for a 16:9 picture
bool screenWide = false;      // the picture on the screen is a 16:9 one
bool toggleFullscreen = false; // Alt+Enter, handled by the loop
bool screenDirty = false; // frameRgba changed since the GDI copy was made
uint64_t frameContent = 0; // identity of frameRgba (0: unknown)
#ifdef IB_HAS_VULKAN
ib::native::VulkanPresenter* presenter = nullptr;
#endif
ib::app::BugRecorder* bugs = nullptr; // keeps the last errors for the F5 report

fs::path exeDir() {
    wchar_t buffer[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, buffer, DWORD(std::size(buffer)));
    return fs::path(std::wstring(buffer, n)).parent_path();
}

// Disc provider of the installation: the extracted files (data\disc.index).
// Installations made before IB08 (raw tracks in disc\) must be installed again.
std::unique_ptr<ib::port::FileTreeDisc> openDisc(const fs::path& dir) {
    if (fs::exists(dir / "data" / "disc.index"))
        return std::make_unique<ib::port::FileTreeDisc>(dir / "data" / "files", ib::port::loadIndex(dir / "data" / "disc.index"));
    throw std::runtime_error("no game data in " + dir.string() + " (install the game again with Illbleed-Recompiler)");
}

// The texts of a language pack in the game (IB17-L2): what of it the game shows, and the disc with it. Whatever goes
// wrong, the disc stays as it is and the game is in English.
struct GameLanguage {
    const ib::native::LanguagePack* pack = nullptr;
    ib::native::TranslatedFiles made;
    size_t refused = 0; // messages of the pack that stay in English
    std::vector<std::string> problems;
};
GameLanguage gameLanguage(const fs::path& dir, const ib::native::LanguagePack* pack) {
    GameLanguage out;
    if (!(out.pack = pack)) return out;
    const auto texts = ib::native::LanguageTexts::load(*pack, dir / "data" / "files");
    out.made = ib::native::TranslatedFiles::make(*pack, texts, dir / "data" / "files");
    out.refused = texts.refused + out.made.refused;
    out.problems = texts.problems;
    out.problems.insert(out.problems.end(), out.made.problems.begin(), out.made.problems.end());
    return out;
}
void translate(ib::port::FileTreeDisc& disc, GameLanguage& language) {
    if (language.made.files.empty()) return;
    try { disc.replace(std::move(language.made.files)); }
    catch (const std::exception& error) {
        language.problems.push_back(std::string("textos do idioma: ") + error.what());
        language.refused += std::exchange(language.made.shown, 0);
    }
    language.made.files.clear();
}
// The disc that a recording was made with: the texts are part of the game's memory, so the pack has to be the same.
std::unique_ptr<ib::port::FileTreeDisc> openDisc(const fs::path& dir, const ib::port::SessionHeader& recorded) {
    auto disc = openDisc(dir);
    if (recorded.language.empty()) return disc;
    const auto packs = ib::native::LanguagePacks::discover(dir / "idiomas");
    const auto language = ib::native::languageOf(recorded.language);
    const auto* pack = language ? packs.find(*language) : nullptr;
    if (!pack) throw std::runtime_error("the recording needs the language pack " + recorded.language);
    auto texts = gameLanguage(dir, pack);
    translate(*disc, texts);
    if (disc->replacedIdentity() != recorded.texts) throw std::runtime_error("the recording was made with another version of the language pack " + recorded.language);
    return disc;
}

void message(const std::string& text) {
    if (bugs) bugs->error(text);
    MessageBoxA(nullptr, text.c_str(), "Illbleed", MB_OK | MB_ICONERROR);
}

// Controls (IB10): keyboard keys from the window plus the active SDL3
// gamepad, mapped through the bindings in controles.txt.
struct Controls {
    ib::native::InputMap map = ib::native::InputMap::defaults();
#ifdef IB_HAS_SDL3
    ib::native::SdlGamepads gamepads;
#endif
    ib::native::InputSnapshot snapshot() {
        ib::native::InputSnapshot in;
        in.keys = keys;
#ifdef IB_HAS_SDL3
        gamepads.pump();
        gamepads.fill(in);
#endif
        return in;
    }
    ib::native::HeldInputs held;     // pressed while the menu closed
    ib::native::DeadZones zones;
    ib::port::PadState poll() {
        auto in = snapshot();
        held.filter(in);
        return map.map(in, zones);
    }
};

void loadControls(Controls& c, const fs::path& file) {
    std::ifstream in(file);
    if (!in) {
        std::ofstream(file) << "# Illbleed: controles (acao = entradas). Entradas: key:<tecla>, button:<botao>, axis:<eixo>[+|-]\n"
                            << c.map.save();
        return;
    }
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string error;
    if (!c.map.load(text, error)) message("controles.txt: " + error + "\nUsando os controles padrao.");
}

// The window as the frame sink: RGBA rows to the GDI back buffer (BGRX).
class WindowFrames final : public ib::port::FrameSink {
public:
    void present(const ib::port::FrameView& f) override {
        // The GDI copy (BGRX) is made only when the window is painted by GDI.
        if (f.rgba.empty()) {
            frameRgba.clear();
            frameContent = 0;
            screenWide = false;
        } else if (f.content && f.content == frameContent && frameRgba.size() == f.rgba.size()) {
            // The same high-resolution picture as the last field: nothing to copy.
        } else {
            frameContent = f.content;
            frameRgba.assign(f.rgba.begin(), f.rgba.end());
            screenWidth = f.width;
            screenHeight = f.height;
            screenWide = f.wide;
        }
        screenDirty = true;
        presented = true;
    }
    bool presented = false;
};

// Window modes (configuracoes.toml [tela] modo): a framed window, a borderless
// window that covers the monitor (fullscreen), or a borderless window. Both
// windows use the size of [tela] tamanho; the player can still drag the framed
// one. Alt+Enter switches between the window and fullscreen.
ib::native::GameSettings::Window windowMode = ib::native::GameSettings::Window::Windowed;
WINDOWPLACEMENT windowedPlacement{sizeof(WINDOWPLACEMENT)};
MONITORINFO monitorOf(HWND window) {
    MONITORINFO info{sizeof(MONITORINFO)};
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info);
    return info;
}
SIZE frameSize() { // borders and title of the framed window
    RECT r{};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    return {r.right - r.left, r.bottom - r.top};
}
// Largest picture height whose framed window fits the monitor.
int maxWindowHeight(HWND window) {
    const RECT work = monitorOf(window).rcWork;
    const SIZE frame = frameSize();
    return std::min(int(work.bottom - work.top - frame.cy), int(work.right - work.left - frame.cx) * (wideWindow ? 9 : 3) / (wideWindow ? 16 : 4));
}
// Gives the framed window a picture of that height, moved only as needed to stay on the monitor.
void resizeWindowed(HWND window, int height) {
    if (windowMode == ib::native::GameSettings::Window::Windowed) GetWindowPlacement(window, &windowedPlacement);
    const MONITORINFO info = monitorOf(window);
    const SIZE frame = frameSize();
    const LONG w = ib::native::pictureWidth(height, wideWindow) + frame.cx, h = height + frame.cy;
    RECT& r = windowedPlacement.rcNormalPosition; // relative to the work area of the monitor
    r.left = std::max(info.rcMonitor.left, std::min(r.left, info.rcMonitor.left + (info.rcWork.right - info.rcWork.left) - w));
    r.top = std::max(info.rcMonitor.top, std::min(r.top, info.rcMonitor.top + (info.rcWork.bottom - info.rcWork.top) - h));
    r.right = r.left + w;
    r.bottom = r.top + h;
    windowedPlacement.showCmd = SW_SHOWNORMAL;
    if (windowMode == ib::native::GameSettings::Window::Windowed) SetWindowPlacement(window, &windowedPlacement);
}
void applyWindowMode(HWND window, ib::native::GameSettings::Window mode, int height) {
    using W = ib::native::GameSettings::Window;
    if (windowMode == W::Windowed) GetWindowPlacement(window, &windowedPlacement);
    windowMode = mode;
    if (mode == W::Windowed) {
        SetWindowLongW(window, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        if (windowedPlacement.length) SetWindowPlacement(window, &windowedPlacement);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        return;
    }
    RECT area = monitorOf(window).rcMonitor;
    if (mode == W::Borderless) { // centred
        const LONG w = ib::native::pictureWidth(height, wideWindow);
        area.left += (area.right - area.left - w) / 2;
        area.top += (area.bottom - area.top - height) / 2;
        area.right = area.left + w;
        area.bottom = area.top + height;
    }
    SetWindowLongW(window, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowPos(window, HWND_TOP, area.left, area.top, area.right - area.left, area.bottom - area.top,
                 SWP_FRAMECHANGED | SWP_SHOWWINDOW);
}

void useShape(const ib::native::GameSettings& settings) {
    using S = ib::native::GameSettings::Shape;
    stretchPicture = settings.shape == S::Fill;
    wideWindow = settings.shape == S::Wide;
#ifdef IB_HAS_VULKAN
    if (presenter) presenter->setStretch(stretchPicture);
#endif
}
void useQuality(ib::boot::BootBus& bus, const ib::native::GameSettings& settings) { // what the card has not is left out by the renderer
    bus.renderScale = unsigned(std::clamp(settings.scale, 1, 4));
    bus.renderSamples = unsigned(settings.smoothing);
    bus.renderAnisotropy = unsigned(settings.textureFilter);
    bus.renderContact = settings.contactShadow;
    bus.renderMiddle = settings.sixty;
}
std::chrono::nanoseconds nanoseconds(double seconds) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::duration<double>(seconds));
}
uint32_t sideOf(const ib::native::GameSettings& settings) {
    return settings.shape == ib::native::GameSettings::Shape::Wide ? ib::pvr::kWideSide : 0;
}

LRESULT CALLBACK windowProc(HWND window, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_SYSKEYDOWN:
        if (wParam == VK_RETURN && (lParam & (1 << 29))) { // Alt+Enter
            if (!(lParam & (1 << 30))) toggleFullscreen = true;
            return 0;
        }
        if (wParam == VK_F10) { // arrives as a system key
            if (!(lParam & (1 << 30))) keyPresses.push_back(VK_F10);
            return 0;
        }
        keys[wParam & 255] = true;
        return 0;
    case WM_KEYDOWN:
        keys[wParam & 255] = true;
        if (!(lParam & (1 << 30))) keyPresses.push_back(UINT(wParam)); // not auto-repeat
        return 0;
    case WM_KEYUP: case WM_SYSKEYUP:
        keys[wParam & 255] = false;
        return 0;
    case WM_KILLFOCUS:
        keys.fill(false);
        return 0;
    case WM_SIZE:
#ifdef IB_HAS_VULKAN
        if (presenter) presenter->resized();
#endif
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const HDC dc = BeginPaint(window, &paint);
#ifdef IB_HAS_VULKAN
        if (presenter) { EndPaint(window, &paint); return 0; } // Vulkan draws the window
#endif
        RECT area{};
        GetClientRect(window, &area);
        if (screenDirty) {
            screenDirty = false;
            if (frameRgba.empty()) std::fill(screen.begin(), screen.end(), 0u);
            else {
                screen.resize(frameRgba.size());
                for (size_t i = 0; i < frameRgba.size(); ++i) {
                    const uint32_t p = frameRgba[i];
                    screen[i] = (p & 0xff) << 16 | (p & 0xff00) | ((p >> 16) & 0xff);
                }
            }
        }
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = screenWidth;
        info.bmiHeader.biHeight = -screenHeight;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        SetStretchBltMode(dc, COLORONCOLOR);
        const auto at = ib::native::pictureArea(area.right, area.bottom, stretchPicture, screenWide);
        const HBRUSH black = HBRUSH(GetStockObject(BLACK_BRUSH));
        const RECT bars[] = {{0, 0, area.right, at.y}, {0, at.y + at.height, area.right, area.bottom},
                             {0, at.y, at.x, at.y + at.height}, {at.x + at.width, at.y, area.right, at.y + at.height}};
        for (const RECT& bar : bars) if (bar.right > bar.left && bar.bottom > bar.top) FillRect(dc, &bar, black);
        StretchDIBits(dc, at.x, at.y, at.width, at.height, 0, 0, screenWidth, screenHeight, screen.data(), &info,
                      DIB_RGB_COLORS, SRCCOPY);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_DESTROY:
        running = false;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, msg, wParam, lParam);
}

// IB15: everything the game runs is compiled at installation: the boot file, the
// IP.BIN bootstrap, the routines the game copies to RAM and the sound driver.
void compiledCode(ib::boot::HybridMachine::Inputs& in) {
    in.bootstrap = {&ib::bootimage::runBlock, ib::bootimage::words, ib::bootimage::wordCount};
    in.codeCopies = ib::boot::usCodeCopies();
    in.soundDriver = &ib::sound::runDriver;
    in.sdk = &ib::sdk::installUs; // the SDK's hardware functions, in C++
}

// Headless check used by the Builder: boot from the disc and reach the first
// frame drawn by the game and the first audible sound within the field budget.
int verify(const fs::path& dir, uint64_t budget) {
    auto disc = openDisc(dir);
    ib::boot::HybridMachine::Inputs in;
    in.disc = disc.get();
    compiledCode(in);
    ib::boot::HybridMachine m(in);
    // The game stays silent until Start: one press at the 120th controller poll.
    uint32_t polls = 0;
    ib::port::FunctionPad pad([&polls] {
        ib::port::PadState s;
        ++polls;
        if (polls >= 120 && polls < 124) s.buttons = ib::port::PadStart;
        return s;
    });
    m.bus.pad = &pad;
    bool blank = false, drawn = false;
    m.bus.onVblank = [&](bool odd) {
        std::vector<uint32_t> pixels;
        int w = 0, h = 0;
        const bool visible = ib::pvr::readFramebuffer([&](uint32_t r) { return m.bus.reg(r); }, m.bus.vram, odd, pixels, w, h);
        bool varied = false;
        for (auto p : pixels) if (p != pixels[0]) { varied = true; break; }
        if (m.bus.renders && (!visible || !varied)) blank = true;
        if (visible && varied && blank && m.bus.renders) drawn = true;
    };
    uint64_t drawnField = 0, soundField = 0;
    while ((!drawn || !soundField) && m.bus.fields < budget) {
        m.step();
        if (drawn && !drawnField) drawnField = m.bus.fields;
        if (!soundField && m.aica.output.keyOns && m.aica.output.audibleFrames) soundField = m.bus.fields;
    }
    const bool ok = drawn && soundField;
    if (ok)
        std::printf("verify ok: first drawn frame at field %llu, first sound at field %llu\n",
                    static_cast<unsigned long long>(drawnField), static_cast<unsigned long long>(soundField));
    else
        std::printf("verify failed after %llu fields (drawn=%d sound=%d)\n",
                    static_cast<unsigned long long>(m.bus.fields), int(drawn), int(soundField != 0));
    return ok ? 0 : 1;
}

// Saves (IB11): the console flash and the memory card of slot A1.
using ib::app::cardStoreIn;
using ib::app::flashStoreIn;

// A recorded session (IB16.0) is a folder: gravacao.txt, the saves it started from (inicio)
// and the ones it left (fim). The player's own saves are never read or written.
const char* const kSessionFile = ib::app::Campaign::kRecording;

int replay(const fs::path& dir, const fs::path& folder) {
    try {
        const auto session = ib::port::readSession(folder / kSessionFile);
        const auto flash = flashStoreIn(folder / "inicio").load(), card = cardStoreIn(folder / "inicio").load();
        auto disc = openDisc(dir, session.header);
        ib::boot::HybridMachine::Inputs in;
        in.disc = disc.get();
        compiledCode(in);
        std::printf("gravacao: versao %s, %llu campos, %llu leituras do controle, %zu saves%s\n", session.header.version.c_str(),
                    static_cast<unsigned long long>(session.digests.size()), static_cast<unsigned long long>(session.polls),
                    session.saves.size(), session.end ? "" : ", interrompida");
        std::fflush(stdout);
        ib::boot::ReplayOptions options;
        options.progress = [](uint64_t field, uint64_t of) {
            if (field % 3600) return;
            std::printf("campo %llu de %llu\n", static_cast<unsigned long long>(field), static_cast<unsigned long long>(of));
            std::fflush(stdout);
        };
        const auto r = ib::boot::replaySession(in, session, flash.data, card.data, options);
        if (!r.error.empty()) std::printf("erro repetido no fim: %s\n", r.error.c_str());
        if (r.same) {
            std::printf("reproducao igual: %llu campos, %llu leituras do controle\n", static_cast<unsigned long long>(r.fields),
                        static_cast<unsigned long long>(r.polls));
            return 0;
        }
        std::printf("reproducao diferente no campo %llu, leitura %llu do controle: %s\n", static_cast<unsigned long long>(r.field),
                    static_cast<unsigned long long>(r.pollAt), r.what.c_str());
        return 1;
    } catch (const std::exception& error) {
        std::printf("nao reproduzida: %s\n", error.what());
        return 2;
    }
}

// The same replay for the sessions of a campaign: several at a time, behind the other programs.
ib::app::Campaign::Replay campaignReplay(const fs::path& dir) {
    return [dir](const ib::port::Session& session, const std::vector<uint8_t>& flash, const std::vector<uint8_t>& card,
                 const std::function<void(uint64_t)>& progress) {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        auto disc = openDisc(dir, session.header);
        ib::boot::HybridMachine::Inputs in;
        in.disc = disc.get();
        compiledCode(in);
        ib::boot::ReplayOptions options;
        options.progress = [&](uint64_t field, uint64_t) { progress(field); };
        options.coverage = true;
        return ib::boot::replaySession(in, session, flash, card, options);
    };
}

// What was written to the file is on the disk before this returns, also if the power fails next.
void toDisk(const fs::path& file) {
    const HANDLE h = CreateFileW(file.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    FlushFileBuffers(h);
    CloseHandle(h);
}

// The value after `name` in the command line, or nothing. Throws when the value is missing.
std::optional<fs::path> folderArgument(const wchar_t* name) {
    int count = 0;
    std::optional<fs::path> found;
    wchar_t** words = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!words) return found;
    bool missing = false;
    for (int i = 1; i < count; ++i)
        if (std::wstring_view(words[i]) == name) {
            if (i + 1 < count && words[i + 1][0] && words[i + 1][0] != L'-') found = fs::absolute(words[i + 1]);
            else missing = true;
            break;
        }
    LocalFree(words);
    if (missing) throw std::runtime_error(fs::path(name).string() + " precisa de uma pasta");
    return found;
}

// The number after `name`, or nothing. Throws when it is not one.
std::optional<double> numberArgument(const wchar_t* name) {
    int count = 0;
    std::optional<double> found;
    wchar_t** words = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!words) return found;
    bool wrong = false;
    for (int i = 1; i < count; ++i)
        if (std::wstring_view(words[i]) == name) {
            wchar_t* stop = nullptr;
            const double v = i + 1 < count ? std::wcstod(words[i + 1], &stop) : 0;
            if (stop && stop != words[i + 1] && !*stop && v >= 0 && v < 1e6) found = v;
            else wrong = true;
            break;
        }
    LocalFree(words);
    if (wrong) throw std::runtime_error(fs::path(name).string() + " precisa de um numero de minutos");
    return found;
}

std::wstring wide(const std::string& s) { // from UTF-8
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}

// A recorded session with picture and sound (IB16.2). It is the same replay as the check: the
// recording plays, field by field, and the state of the game is compared all the time. Nothing
// is written, neither saves nor settings. 0: seen, or closed before; 1: another game; 2: not played.
int watch(HINSTANCE instance, const fs::path& dir, const fs::path& folder, double fromMinutes, bool quiet, bool report) {
    const wchar_t* const kTitle = L"Illbleed (gravação)";
    struct Unset { // the picture is of this session only
        ~Unset() {
#ifdef IB_HAS_VULKAN
            presenter = nullptr;
#endif
        }
    };
    try {
        const auto session = ib::port::readSession(folder / kSessionFile);
        const auto flash = flashStoreIn(folder / "inicio").load(), card = cardStoreIn(folder / "inicio").load();
        const uint64_t of = session.digests.size();
        const uint64_t from = std::min<uint64_t>(uint64_t(fromMinutes * 3600 / 1.001), of);
        auto settings = ib::native::GameSettings::defaults(ib::native::Installation::load(dir).edition);
        if (fs::exists(dir / "configuracoes.toml")) settings.load(dir / "configuracoes.toml");
        auto disc = openDisc(dir, session.header);
        ib::boot::HybridMachine::Inputs in;
        in.disc = disc.get();
        compiledCode(in);
        ib::native::render::Backend* picture = nullptr; // the software one
#ifdef IB_HAS_VULKAN
        ib::native::render::VulkanBackend vulkan; // before the machine: a render in flight still uses it
        if (settings.vulkan && vulkan.available()) picture = &vulkan;
#endif
        ib::boot::SessionReplay replay(in, session, flash.data, card.data);
        auto& m = replay.machine();
        useQuality(m.bus, settings);
        m.bus.renderSide = sideOf(settings);
        WindowFrames frames;
#ifdef IB_HAS_SDL3
        ib::native::SdlAudio sound;
        sound.setMuted(settings.mute || quiet);
        sound.setGain(float(settings.volume) / 100.f);
        ib::port::AudioSink* const speaker = sound.available() ? &sound : nullptr;
#else
        ib::port::AudioSink* const speaker = nullptr;
#endif
        WNDCLASSW cls{};
        cls.lpfnWndProc = windowProc;
        cls.hInstance = instance;
        cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1)); // app/res/program.rc.in
        cls.lpszClassName = L"IllbleedGravacao";
        RegisterClassW(&cls);
        RECT rect{0, 0, kWidth, kHeight};
        AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
        HWND window = CreateWindowW(cls.lpszClassName, kTitle, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                                    rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
        if (!window) throw std::runtime_error("a janela nao abriu");
        ShowWindow(window, SW_SHOWNORMAL);
        const Unset unset;
#ifdef IB_HAS_VULKAN
        auto vulkanWindow = std::make_unique<ib::native::VulkanPresenter>(window, instance);
        if (vulkanWindow->available()) {
            presenter = vulkanWindow.get();
            presenter->setVsync(settings.vsync);
            presenter->setSmooth(settings.smooth);
        }
#endif
        useShape(settings);
        const int height = ib::native::GameSettings::fitWindowHeight(settings.windowHeight, maxWindowHeight(window));
        if (height != kHeight || wideWindow) resizeWindowed(window, height);
        auto show = [&] {
#ifdef IB_HAS_VULKAN
            if (presenter && presenter->present(frameRgba.empty() ? nullptr : frameRgba.data(), uint32_t(frameRgba.empty() ? 0 : screenWidth),
                                                uint32_t(frameRgba.empty() ? 0 : screenHeight), frameContent, screenWide))
                return;
            presenter = nullptr;
#endif
            InvalidateRect(window, nullptr, FALSE);
        };
        auto title = [&](const std::wstring& state) {
            SetWindowTextW(window, (std::wstring(kTitle) + L": " + wide(ib::app::playedTime(replay.result().fields)) + L" de " +
                                    wide(ib::app::playedTime(of)) + state + L" | Espaço: pausa, seta para a direita: avança, Esc: fecha").c_str());
        };
        using clock = std::chrono::steady_clock;
        auto deadline = clock::now();
        bool paused = false, seen = false, playing = true;
        ib::native::BetweenPace betweenPace;
        std::wstring state;
        for (uint64_t turn = 0; running; ++turn) {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (!running) break;
            for (UINT vk : std::exchange(keyPresses, {})) {
                if (vk == VK_ESCAPE) DestroyWindow(window);
                if (vk == VK_SPACE) paused = !paused;
            }
            if (!running) break;
            const bool there = replay.result().fields >= from; // before it: no picture, no sound, no waiting
            if (there && !seen) {
                seen = true;
                m.bus.renderBackend = picture;
                m.bus.asyncRender = true; // as in the game
                m.attachFrames(frames);
                deadline = clock::now();
            }
            const bool fast = playing && !paused && keys[VK_RIGHT];
            const std::wstring now = !playing ? state : !there ? L" (indo até " + wide(ib::app::playedTime(from)) + L")" : paused ? L" (em pausa)" : fast ? L" (avançando)" : L"";
            if (now != state || turn % 30 == 0) title(state = now);
            if (there && (paused || !playing)) {
                show();
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
                deadline = clock::now();
                continue;
            }
            m.aica.audio = there && !fast ? speaker : nullptr;
            const uint64_t samples = m.aica.samples;
            const auto began = clock::now();
            const double drawingBefore = m.bus.renderWaitSeconds;
            if (!replay.step()) {
                playing = false;
                const auto& r = replay.result();
                state = r.same ? L" (fim: igual ao que foi gravado)" : L" (parou: ficou diferente do que foi gravado)";
                title(state);
                if (!r.same && !quiet)
                    MessageBoxW(window, (L"A reprodução ficou diferente da gravação aos " + wide(ib::app::playedTime(r.field)) + L" (campo " +
                                         std::to_wstring(r.field) + L").\nUse \"Conferir tudo\" na janela da campanha para ver o motivo.").c_str(), L"Illbleed", MB_OK | MB_ICONWARNING);
                seen = true;
                if (quiet) DestroyWindow(window); // a test
                continue;
            }
            if (!there) { deadline = clock::now(); continue; }
            const auto period = std::chrono::nanoseconds(int64_t((m.aica.samples - samples) * 1000000000ull / 44100));
            if (settings.sixty) // as in the game
                m.bus.renderMiddle = betweenPace.field(clock::now() - began, nanoseconds(m.bus.renderWaitSeconds - drawingBefore), period);
            if (!fast || turn % 8 == 0) show();
            deadline += period;
            const auto at = clock::now();
            if (fast || at - deadline > std::chrono::milliseconds(100)) deadline = at;
            else if (deadline > at) std::this_thread::sleep_until(deadline);
        }
        const auto& r = replay.result();
        if (report)
            std::printf("assistida: %llu de %llu campos%s\n", static_cast<unsigned long long>(r.fields), static_cast<unsigned long long>(of),
                        r.same ? ", igual" : playing ? ", fechada antes do fim" : ", diferente");
        return playing || r.same ? 0 : 1;
    } catch (const std::exception& error) {
        if (report) std::printf("nao reproduzida: %s\n", error.what());
        if (!quiet) MessageBoxW(nullptr, (L"A gravação não pôde ser aberta: " + wide(error.what())).c_str(), L"Illbleed", MB_OK | MB_ICONERROR);
        return 2;
    }
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int show) {
    const fs::path dir = exeDir();
    const std::wstring args = commandLine ? commandLine : L"";
    try {
        // Console output for the Builder: inherited handle when redirected, else the parent console.
        auto console = [] {
            if (_fileno(stdout) >= 0) return true;
            if (!AttachConsole(ATTACH_PARENT_PROCESS) && GetLastError() != ERROR_ACCESS_DENIED) return false;
            return std::freopen("CONOUT$", "w", stdout) != nullptr;
        };
        if (args.rfind(L"--verify", 0) == 0) {
            console();
            const int result = verify(dir, 2000);
            std::fflush(stdout);
            return result;
        }
        if (args == L"--version") {
            console();
            std::printf("Illbleed Recompiled %s (hybrid boot)\n", IB_VERSION_TEXT);
            return 0;
        }
        std::optional<fs::path> replayFolder, campaignFolder;
        try {
            replayFolder = folderArgument(L"--reproduzir");
            campaignFolder = folderArgument(L"--verificar-campanha");
        } catch (const std::exception& error) { // no message box: a script may be waiting
            console();
            std::printf("nao reproduzida: %s\n", error.what());
            std::fflush(stdout);
            return 2;
        }
        if (replayFolder) {
            console();
            const int result = replay(dir, *replayFolder);
            std::fflush(stdout);
            return result;
        }
        if (campaignFolder) {
            console();
            SetConsoleOutputCP(CP_UTF8);
            const int result = ib::app::checkCampaign(*campaignFolder, campaignReplay(dir));
            std::fflush(stdout);
            return result;
        }
        if (const auto watched = folderArgument(L"--assistir")) {
            const bool quiet = args.find(L"--sem-avisos") != std::wstring::npos; // for the tests: silent, closes by itself
            const bool report = quiet ? console() : _fileno(stdout) >= 0;
            const int result = watch(instance, dir, *watched, numberArgument(L"--a-partir").value_or(0), quiet, report);
            if (report) std::fflush(stdout);
            return result;
        }
        if (args.find(L"--campanha") != std::wstring::npos) {
            ib::app::MonitorOptions options;
            options.version = IB_VERSION_TEXT;
            options.root = folderArgument(L"--pasta").value_or(fs::path{});
            options.test = args.find(L"--teste") != std::wstring::npos;
            options.replay = campaignReplay(dir);
            options.route = folderArgument(L"--rota").value_or(fs::path{});
            if (!options.route.empty() && !options.test) throw std::runtime_error("--rota so vale com --teste.");
            return ib::app::campaignWindow(instance, options);
        }
        const auto recordFolder = folderArgument(L"--gravar");
        if (recordFolder && fs::exists(*recordFolder / kSessionFile))
            throw std::runtime_error("Ja existe uma gravacao em " + recordFolder->string() + ". Escolha outra pasta.");
        // For the tests: the buttons come from a file, and the game closes where it ends.
        std::optional<ib::port::InputRoute> route;
        if (const auto file = folderArgument(L"--rota")) {
            if (!recordFolder) throw std::runtime_error("--rota so vale com --gravar.");
            route = ib::port::readRoute(*file);
        }
        const bool portuguese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE;
        ib::app::BugRecorder recorder(dir, portuguese);
        struct Unset { ~Unset() { bugs = nullptr; } } unset;
        bugs = &recorder;
        // The log of this session; the one of the session before it stays beside it (a player often opens the game
        // again before sending the log). A second copy of the game adds to the log that the first one has open.
        std::error_code logError;
        const fs::path logs = dir / "logs";
        fs::create_directories(logs, logError);
        const bool alone = ib::native::keepPreviousLog(logs / "illbleed.log", logs / "illbleed-anterior.log");
        std::ofstream diag(logs / "illbleed.log", alone ? std::ios::trunc : std::ios::app);
        if (diag) diag << "Illbleed Recompiled " << IB_VERSION_TEXT << "\ncompilador: " << ib::native::compilerText() << std::endl;
        recorder.setLog([&diag](const std::string& text) {
            std::string row = text;
            for (char& c : row) if (c == '\n' || c == '\r') c = ' ';
            if (diag) diag << "aviso: " << row << std::endl;
        });
        // Saves (IB11): console flash and the memory card in slot A1, each as a
        // versioned container with the previous generation kept as a backup.
        // A raw flash.bin from earlier installations is migrated.
        // Player settings (configuracoes.toml) and the saves folder chosen at installation.
        const fs::path settingsFile = dir / "configuracoes.toml";
        std::string badInstallation;
        const auto installation = ib::native::Installation::load(dir, &badInstallation);
        if (!badInstallation.empty()) message("instalacao.toml: valores ignorados:\n" + badInstallation);
        auto settings = ib::native::GameSettings::defaults(installation.edition);
        if (!fs::exists(settingsFile)) settings.save(settingsFile);
        else if (const auto problems = settings.load(settingsFile); !problems.empty())
            message("configuracoes.toml: valores ignorados:\n" + problems);
        // Language packs (IB17-L): the ones in idiomas\\, and the texts of the chosen one that are for this disc. Without
        // them the game is in English and gets the bytes of the disc. The disc has one language while the game is open:
        // another choice in the menu is for the next time. A recording names its language; a save is of any.
        const auto languagePacks = ib::native::LanguagePacks::discover(dir / "idiomas");
        auto disc = openDisc(dir);
        GameLanguage chosenLanguage;
        std::string languageText;
        const auto loadLanguage = [&] {
            chosenLanguage = gameLanguage(dir, languagePacks.find(settings.language));
        };
        const auto logLanguage = [&](const char* name) {
            const auto line = ib::native::languageLine(settings.language, chosenLanguage.pack, chosenLanguage.made.shown, chosenLanguage.refused);
            if (diag) {
                for (const auto& problem : chosenLanguage.problems) diag << "aviso: " << problem << '\n';
                diag << name << ": " << line << std::endl;
            }
            return line;
        };
        if (diag) for (const auto& problem : languagePacks.problems) diag << "aviso: " << problem << '\n';
        loadLanguage();
        translate(*disc, chosenLanguage);
        languageText = logLanguage("idioma do jogo");
        // What the game is in until it closes.
        const auto playedLanguage = chosenLanguage.made.shown ? settings.language : ib::native::Language::English;
        // A recorded session starts from its own folder and leaves its saves there.
        const fs::path saves = recordFolder ? *recordFolder / "fim" : ib::native::savesFolder(dir);
        const fs::path startSaves = recordFolder ? *recordFolder / "inicio" : saves;
        ib::native::SaveStore flashStore = flashStoreIn(saves), cardStore = cardStoreIn(saves);
        const auto flashSave = flashStoreIn(startSaves).load();
        const auto cardSave = cardStoreIn(startSaves).load();
        ib::boot::VmuDevice card;
        if (!cardSave.data.empty()) card.flash = cardSave.data;
        if (!flashSave.note.empty() || !cardSave.note.empty())
            message("Save recuperado de uma copia anterior:\n" + flashSave.note + "\n" + cardSave.note);
        ib::boot::HybridMachine::Inputs in;
        in.disc = &recorder.meter(*disc);
        in.flashImage = flashSave.data;
        const ib::port::FixedClock powerOn(ib::port::HostClock().secondsSince1950());
        in.clock = &powerOn; // the only time the console takes from the computer
        compiledCode(in);
        bool useVulkan = false;
        // Set when the software model draws although the settings ask for the card.
        auto drawingProblem = ib::native::VulkanProblem::None;
        const bool vulkanAsked = settings.vulkan && args.find(L"--software") == std::wstring::npos;
#ifdef IB_HAS_VULKAN
        // Declared before the machine: a render in flight still uses it.
        // Renderer (IB13): Vulkan when a Vulkan 1.3 GPU is present, the software model otherwise
        // and for any frame Vulkan cannot render.
        ib::native::render::VulkanBackend vulkan;
        if (vulkanAsked) {
            useVulkan = vulkan.available();
            if (!useVulkan) {
                drawingProblem = vulkan.problem();
                recorder.error(std::string("desenho por software, o jogo pode ficar lento: ") + ib::native::problemText(drawingProblem).log);
            }
        }
#endif
        ib::native::OptionsLine optionsLine; // before the machine for the same reason
        const auto texturePacks = ib::native::render::TexturePacks::discover(dir / "mods");
        ib::native::render::TextureReplacer textures(texturePacks);
        ib::boot::HybridMachine m(in);
        m.bus.vmu = &card;
        if (textures.active()) m.bus.renderTextures = &textures;
#ifdef IB_HAS_VULKAN
        if (useVulkan) m.bus.renderBackend = &vulkan;
#endif
        useQuality(m.bus, settings);
        m.bus.renderSide = sideOf(settings);
        m.bus.editRender = [&]() -> ib::pvr::RenderEdit {
            if (!settings.optionsLine) return {};
            return [&optionsLine, look = optionsLine.look()](ib::native::render::RenderList& list) {
                optionsLine.shown(ib::native::OptionsLine::draw(list, look));
            };
        };
        uint64_t softwareFrames = 0; // frames Vulkan could not draw
        bool simplifiedNoted = false;
        double cardSeconds = 0, copySeconds = 0; // read here, when no picture is being drawn
        ib::native::SoftwareFall fall;
        ib::native::DisplayPace pace;
        ib::native::BetweenPace betweenPace; // the pictures between two of the game, while this PC keeps up with them
        bool startNotice = false; // the text of the opening is still the one on the screen
        m.bus.onRender = [&](const ib::pvr::RenderStats& stats) {
            if (stats.fallbacks) optionsLine.shown(false); // the software picture has no added line
#ifdef IB_HAS_VULKAN
            if (stats.fallbacks && !softwareFrames++)
                recorder.error(std::string("o Vulkan nao desenhou um quadro; usado o desenho por software: ") +
                               ib::native::problemText(vulkan.problem()).log);
            if (fall.add(stats.fallbacks != 0)) {
                drawingProblem = vulkan.problem();
                recorder.error("o desenho continua por software, o jogo pode ficar lento");
                startNotice = false;
                recorder.notice(ib::native::softwareNotice(drawingProblem, portuguese), 12);
            }
            cardSeconds = vulkan.cardSeconds();
            copySeconds = vulkan.copySeconds();
            if (!simplifiedNoted && vulkan.simplified()) {
                simplifiedNoted = true;
                recorder.error("a placa de video nao aguentou a qualidade escolhida; quadro desenhado sem as melhorias");
            }
#endif
        };
        std::optional<ib::app::FileLock> sessionLock; // the monitor sees that the game is open
        std::unique_ptr<ib::boot::SessionRecorder> session;
        if (recordFolder) {
            fs::create_directories(startSaves);
            fs::create_directories(saves);
            for (const auto& folder : {startSaves, saves})
                if (flashStoreIn(folder).save(m.firmware.flash()) || cardStoreIn(folder).save(card.flash))
                    throw std::runtime_error("Nao foi possivel escrever em " + folder.string());
            sessionLock.emplace(*recordFolder / ib::app::kGameLock);
            if (!sessionLock->held()) throw std::runtime_error("Outro jogo esta gravando em " + recordFolder->string() + ".");
            session = std::make_unique<ib::boot::SessionRecorder>(*recordFolder / kSessionFile, IB_VERSION_TEXT,
                                                                  powerOn.secondsSince1950(), in, m, card,
                                                                  disc->replacedIdentity() ? ib::native::languageInfo(playedLanguage).tag : "",
                                                                  disc->replacedIdentity());
        }
        ib::boot::CardSaver cardSaver;
        Controls controls;
        loadControls(controls, dir / "controles.txt");
        ib::port::PadState lastPoll;
        uint64_t polls = 0;
        ib::port::FunctionPad pad([&] {
            ++polls;
            lastPoll = route ? route->at(polls) : controls.poll();
            // PC SETTINGS in the game's OPTIONS screen (IB17.2). A recording keeps what the game received.
            if (settings.optionsLine) lastPoll = optionsLine.filter(lastPoll, ib::native::OptionsLine::screenIn(m.bus.ram));
            if (session) session->poll(lastPoll);
            return lastPoll;
        });
        m.bus.pad = &pad;
        m.bus.asyncRender = true; // render beside the CPU
        WindowFrames frames;
        m.attachFrames(frames);
#ifdef IB_HAS_SDL3
        // Sound (IB14): the AICA voices on the default playback device; --mute plays silence.
        ib::native::SdlAudio sound;
        sound.setMuted(settings.mute || args.find(L"--mute") != std::wstring::npos);
        sound.setGain(float(settings.volume) / 100.f);
        if (sound.available()) m.aica.audio = &sound;
        else recorder.error("nenhuma saida de som disponivel");
#endif

        WNDCLASSW cls{};
        cls.lpfnWndProc = windowProc;
        cls.hInstance = instance;
        cls.hCursor = LoadCursor(nullptr, IDC_ARROW);
        cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1)); // app/res/program.rc.in
        cls.lpszClassName = L"IllbleedRecompiled";
        RegisterClassW(&cls);
        RECT rect{0, 0, kWidth, kHeight};
        AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
        HWND window = CreateWindowW(cls.lpszClassName, session ? L"Illbleed (gravando)" : L"Illbleed", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                    rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr, instance, nullptr);
        ShowWindow(window, show);
#ifdef IB_HAS_VULKAN
        // Window presentation (IB14 performance): Vulkan scales the picture on the GPU; GDI otherwise.
        std::unique_ptr<ib::native::VulkanPresenter> vulkanWindow;
        if (args.find(L"--gdi") == std::wstring::npos) {
            vulkanWindow = std::make_unique<ib::native::VulkanPresenter>(window, instance);
            if (vulkanWindow->available()) {
                presenter = vulkanWindow.get();
                presenter->setVsync(settings.vsync);
                presenter->setSmooth(settings.smooth);
            } else recorder.error("a janela nao abriu com o Vulkan; usado o GDI: " + vulkanWindow->problem());
        }
#endif
        recorder.attach(window, instance);
        useShape(settings);
        int windowHeight = ib::native::GameSettings::fitWindowHeight(settings.windowHeight, maxWindowHeight(window));
        if (windowHeight != kHeight || wideWindow) resizeWindowed(window, windowHeight);
        if (settings.window != windowMode) applyWindowMode(window, settings.window, windowHeight);
        controls.zones.stick = float(settings.deadZone) / 100.f;
        const std::wstring keysNotice = portuguese ? L"Esc, F10 ou botão Back do controle: configurações" : L"Esc, F10 or the gamepad's Back button: settings";
        if (drawingProblem == ib::native::VulkanProblem::None) recorder.notice(keysNotice, 6);
        else recorder.notice(ib::native::softwareNotice(drawingProblem, portuguese) + L"\n" + keysNotice, 15);
        startNotice = true;
        // The version in the main menu, and a line when there is a newer one. Two small windows over that screen only:
        // the picture and the game's memory are not touched.
        const bool launcher = ib::native::insideLauncher();
        const std::string builderNear = ib::native::builderVersionNear(dir);
        ib::native::OnlineVersion online;
        const auto searchVersion = [&] { // also when the player turns it on; once
            if (settings.searchVersion && !launcher && !recordFolder && !online.started()) online.start();
        };
        searchVersion();
        using Look = ib::app::RecordingNotice::Look;
        ib::app::RecordingNotice versionShown({Look::Corner::BottomRight, 30, 190, RGB(215, 215, 215)});
        ib::app::RecordingNotice warningShown({Look::Corner::TopRight, 30, 230, RGB(255, 214, 102)});
        versionShown.attach(window, instance);
        warningShown.attach(window, instance);
        const std::wstring versionText = L"v" + std::wstring(std::begin(IB_VERSION_TEXT), std::end(IB_VERSION_TEXT) - 1);
        const auto showVersion = [&](bool mainMenu) {
            versionShown.keep(mainMenu ? versionText : std::wstring());
            // Not together with the texts of the recording and of the start, which use the same strip.
            warningShown.keep(!mainMenu || recorder.noticeShown() ? std::wstring()
                                  : ib::native::versionWarning(IB_VERSION_TEXT, builderNear, settings.searchVersion ? online.newest() : "", launcher, portuguese));
        };

        using clock = std::chrono::steady_clock;
        const auto field = std::chrono::nanoseconds(16683350); // 59.94 Hz
        auto deadline = clock::now();
        auto diagStart = clock::now();
        uint64_t diagFields = m.bus.fields, diagSamples = m.aica.samples, diagTurns = 0;
        double diagWait = 0;
        // Settings menu (Esc, F1, F10 or the gamepad's Back button).
        ib::app::SettingsMenu menu(settings, controls.map, portuguese);
        ib::native::InputSnapshot lastPad;
        const auto settingsText = [&settings] { // one line, for the log and the report
            std::istringstream file(settings.text());
            std::string options;
            for (std::string row; std::getline(file, row);)
                if (!row.empty() && row[0] != '#' && row[0] != '[') options += (options.empty() ? "" : ", ") + row;
            return options;
        };
        ib::app::SettingsMenu::Support support;
        const auto languageSupport = [&] {
            support.languages = languagePacks.usable;
            support.languageRefused = chosenLanguage.pack && !chosenLanguage.made.shown;
            support.playedLanguage = playedLanguage;
        };
        auto language = settings.language;
        auto applySettings = [&] {
            settings.save(settingsFile);
            if (diag) diag << "configuracoes: " << settingsText() << std::endl;
            if (std::exchange(language, settings.language) != settings.language) {
                loadLanguage();
                chosenLanguage.made.files.clear();
                logLanguage("idioma escolhido, para quando o jogo abrir de novo");
                languageSupport();
                menu.setSupport(support);
            }
            searchVersion();
            useQuality(m.bus, settings);
            betweenPace.restart();
            m.bus.renderSide = sideOf(settings);
            const bool wasWide = wideWindow;
            useShape(settings);
            const int height = ib::native::GameSettings::fitWindowHeight(settings.windowHeight, maxWindowHeight(window));
            const bool resized = height != windowHeight || wideWindow != wasWide;
            windowHeight = height;
            if (resized) resizeWindowed(window, height);
            if (settings.window != windowMode || (resized && windowMode == ib::native::GameSettings::Window::Borderless))
                applyWindowMode(window, settings.window, height);
            controls.zones.stick = float(settings.deadZone) / 100.f;
#ifdef IB_HAS_VULKAN
            if (presenter) {
                presenter->setVsync(settings.vsync);
                presenter->setSmooth(settings.smooth);
            }
#endif
#ifdef IB_HAS_SDL3
            sound.setMuted(settings.mute || args.find(L"--mute") != std::wstring::npos);
            sound.setGain(float(settings.volume) / 100.f);
#endif
        };
        // Diagnostic recording (F5).
        auto picture = [&] { return ib::native::Picture{frameRgba, screenWidth, screenHeight}; };
        RECT area{}; // the window is already gone when the game closes while recording
        auto counters = [&] {
            if (RECT now{}; GetClientRect(window, &now)) area = now;
            ib::app::BugRecorder::Counters c;
            c.field = m.bus.fields;
            c.renders = m.bus.renders;
            c.between = m.bus.middles;
            c.renderWaitSeconds = m.bus.renderWaitSeconds;
            c.renderSeconds = m.bus.renderSeconds;
            c.soundSeconds = m.bus.soundSeconds;
            c.cardSeconds = cardSeconds;
            c.copySeconds = copySeconds;
#ifdef IB_HAS_SDL3
            c.underruns = sound.underruns;
            c.dropped = sound.framesDropped;
            c.audioQueueMs = sound.queuedMs();
#endif
            c.pad = lastPoll;
            return c;
        };
        const auto details = [&] {
            ib::native::ReportLines d;
            d.push_back({"versao", std::string("Illbleed Recompiled ") + IB_VERSION_TEXT});
            d.push_back({"compilador", ib::native::compilerText()});
            d.push_back({"Builder ao lado", builderNear.empty() ? "nenhum" : builderNear});
            std::string drawing = "software", shown = "GDI";
#ifdef IB_HAS_VULKAN
            if (useVulkan) drawing = "Vulkan (" + vulkan.device() + ")";
            if (presenter)
                shown = "Vulkan (" + presenter->device() + "), " + presenter->mode() + ", refeita " + std::to_string(presenter->rebuilds()) + " vezes, " +
                        std::to_string(pace.skipped()) + " quadros sem mostrar para nao atrasar";
            else if (vulkanWindow) shown += ", o Vulkan falhou: " + vulkanWindow->problem();
#endif
            d.push_back({"desenho em uso", drawing + ", quadros refeitos por software: " + std::to_string(softwareFrames)});
            if (drawingProblem != ib::native::VulkanProblem::None)
                d.push_back({"motivo do desenho por software", ib::native::problemText(drawingProblem).log});
            else if (!vulkanAsked) d.push_back({"motivo do desenho por software", "escolhido"});
            d.push_back({"quadros entre dois do jogo", !settings.sixty ? "desligados" : std::string(betweenPace.on() ? "ligados" : "em pausa agora") +
                                                           ", pausas porque o PC nao acompanhou: " + std::to_string(betweenPace.pauses())});
            d.push_back({"exibicao em uso", shown});
            d.push_back({"janela", std::to_string(area.right) + "x" + std::to_string(area.bottom)});
            d.push_back({"configuracoes", settingsText()});
            d.push_back({"idioma do jogo", languageText});
#ifdef IB_HAS_SDL3
            d.push_back({"saida de som", sound.available() ? "aberta" : "indisponivel"});
#endif
            char place[120];
            std::snprintf(place, sizeof place, "campo %llu, quadro %llu, codigo %08x", static_cast<unsigned long long>(m.bus.fields),
                          static_cast<unsigned long long>(m.bus.renders), m.state.pc);
            d.push_back({"onde o jogo esta", place});
            return d;
        };
        recorder.setDetails(details);
        auto openMenu = [&] {
            support.vulkanRender = useVulkan;
            support.vulkanWindow = false;
            support.sixtyPaused = !betweenPace.on();
#ifdef IB_HAS_VULKAN
            support.vulkanWindow = presenter != nullptr;
            support.samples = int(vulkan.maxSamples());
            support.anisotropy = int(vulkan.maxAnisotropy());
#endif
            support.windowHeight = maxWindowHeight(window);
            support.edition = installation.edition;
            support.launcher = launcher;
            languageSupport();
            menu.setSupport(support);
            if (std::exchange(startNotice, false)) recorder.endNotice();
            menu.open();
        };
        auto menuInput = [&] {
            using K = ib::app::MenuKey;
            const auto pad = controls.snapshot();
            auto pressed = [&](ib::native::PadInput b) {
                return pad.buttons[size_t(b)] && !lastPad.buttons[size_t(b)];
            };
            auto presses = std::exchange(keyPresses, {});
            // F5 belongs to the recording everywhere, also while a key is being chosen.
            for (size_t n = std::erase(presses, UINT(VK_F5)); n; --n) {
                startNotice = false;
                recorder.toggle(picture());
                if (session) session->mark("F5");
            }
            if (!menu.isOpen()) {
                for (UINT vk : presses)
                    if (vk == VK_ESCAPE || vk == VK_F1 || vk == VK_F10) openMenu();
                if (pressed(ib::native::PadInput::Back)) openMenu();
                if (optionsLine.takeOpen() && !menu.isOpen()) openMenu();
                lastPad = pad;
                return;
            }
            if (menu.capturing()) {
                for (UINT vk : presses) {
                    if (vk == VK_ESCAPE || vk == VK_F1 || vk == VK_F10) menu.cancelCapture(); // the menu keys stay free
                    else menu.capture({ib::native::Binding::Kind::Key, uint16_t(vk)});
                    break;
                }
                for (size_t b = 0; b < pad.buttons.size() && menu.capturing(); ++b)
                    if (pad.buttons[b] && !lastPad.buttons[b] && b != size_t(ib::native::PadInput::Back))
                        menu.capture({ib::native::Binding::Kind::Button, uint16_t(b)});
                for (size_t a = 0; a < pad.axes.size() && menu.capturing(); ++a) {
                    const int v = pad.axes[a], before = lastPad.axes[a];
                    if (v > 20000 && before <= 20000) menu.capture({ib::native::Binding::Kind::AxisPositive, uint16_t(a)});
                    else if (v < -20000 && before >= -20000) menu.capture({ib::native::Binding::Kind::AxisNegative, uint16_t(a)});
                }
                lastPad = pad;
                return;
            }
            for (UINT vk : presses) {
                switch (vk) {
                case VK_UP: menu.press(K::Up); break;
                case VK_DOWN: menu.press(K::Down); break;
                case VK_LEFT: menu.press(K::Left); break;
                case VK_RIGHT: menu.press(K::Right); break;
                case VK_RETURN: case VK_SPACE: menu.press(K::Confirm); break;
                case VK_ESCAPE: case VK_BACK: menu.press(K::Back); break;
                case VK_F1: case VK_F10: menu.close(); break;
                default: break;
                }
            }
            using P = ib::native::PadInput;
            if (pressed(P::DpadUp)) menu.press(K::Up);
            if (pressed(P::DpadDown)) menu.press(K::Down);
            if (pressed(P::DpadLeft)) menu.press(K::Left);
            if (pressed(P::DpadRight)) menu.press(K::Right);
            if (pressed(P::South)) menu.press(K::Confirm);
            if (pressed(P::East)) menu.press(K::Back);
            if (pressed(P::Back)) menu.close();
            using A = ib::native::PadAxis;
            auto pushed = [&](A axis, int sign) {
                return pad.axes[size_t(axis)] * sign > 20000 && lastPad.axes[size_t(axis)] * sign <= 20000;
            };
            if (pushed(A::LeftY, -1)) menu.press(K::Up);
            if (pushed(A::LeftY, 1)) menu.press(K::Down);
            if (pushed(A::LeftX, -1)) menu.press(K::Left);
            if (pushed(A::LeftX, 1)) menu.press(K::Right);
            if (!menu.isOpen()) controls.held.hold(pad);
            lastPad = pad;
        };
        auto showFrame = [&](const std::vector<uint32_t>& rgba, int w, int h) {
#ifdef IB_HAS_VULKAN
            if (presenter && presenter->present(rgba.empty() ? nullptr : rgba.data(), uint32_t(rgba.empty() ? 0 : w),
                                                uint32_t(rgba.empty() ? 0 : h), 0, screenWide))
                return;
            if (presenter) recorder.error("a exibicao pelo Vulkan falhou; usado o GDI: " + presenter->problem());
            presenter = nullptr;
#endif
            if (!rgba.empty()) {
                screen.resize(rgba.size());
                for (size_t i = 0; i < rgba.size(); ++i) {
                    const uint32_t p = rgba[i];
                    screen[i] = (p & 0xff) << 16 | (p & 0xff00) | ((p >> 16) & 0xff);
                }
                screenWidth = w;
                screenHeight = h;
                screenDirty = false; // the menu picture is already in the GDI copy
            }
            InvalidateRect(window, nullptr, FALSE);
        };
        // The start of the log: what the game runs with. The lines of the F5 report, without the place in the game.
        if (diag) {
            counters();
            for (const auto& [name, value] : details())
                if (name != "versao" && name != "compilador" && name != "onde o jogo esta" && name != "exibicao em uso") diag << name << ": " << value << '\n';
            for (const auto& [name, value] : ib::app::systemInfo()) diag << name << ": " << value << '\n';
            diag.flush();
        }
        std::string displayLogged; // how the pictures reach the monitor, when it changes
        size_t outsideLogged = 0;
        bool onlineLogged = false;
        auto ended = ib::port::SessionEnd::Closed;
        // The recording ends before the saves are written: they never have what it does not know.
        auto endSession = [&](ib::port::SessionEnd reason, const std::string& text) {
            if (!session) return;
            session->end(reason, card, m, text);
            toDisk(*recordFolder / kSessionFile);
        };
        auto saveAll = [&] {
            if (card.dirty) cardStore.save(card.flash);
            flashStore.save(m.firmware.flash());
        };
        try {
        while (running) {
            recorder.begin(counters());
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (!running) break;
            menuInput();
            if (std::exchange(toggleFullscreen, false)) {
                using W = ib::native::GameSettings::Window;
                settings.window = windowMode == W::Fullscreen ? W::Windowed : W::Fullscreen;
                applySettings();
            }
            // Also when the menu closed in this same field.
            if (menu.takeSettingsChange()) applySettings();
            if (menu.takeControlsChange())
                std::ofstream(dir / "controles.txt", std::ios::trunc)
                    << "# Illbleed: controles (acao = entradas). Entradas: key:<tecla>, button:<botao>, axis:<eixo>[+|-]\n"
                    << controls.map.save();
            if (menu.quitRequested() || (route && route->end && polls >= route->end)) { DestroyWindow(window); continue; }
            if (menu.isOpen()) {
                // Paused: the last picture, dimmed, with the menu on top.
                std::vector<uint32_t> dimmed = frameRgba;
                int w = screenWidth, h = screenHeight;
                if (dimmed.empty()) { w = kWidth; h = kHeight; }
                showVersion(false);
                ib::app::drawMenu(menu, dimmed, w, h);
                showFrame(dimmed, w, h);
                recorder.paused();
                deadline = clock::now() + field;
                std::this_thread::sleep_until(deadline);
                continue;
            }
            // One emulated field per period. Displays can arrive late (a render in flight),
            // so the loop counts fields, not presented pictures; the period is the time
            // of the samples the AICA produced, which keeps the sound at its real speed.
            const uint64_t samplesBefore = m.aica.samples;
            const auto turn = clock::now();
            const double drawingBefore = m.bus.renderWaitSeconds;
            std::chrono::nanoseconds monitor{}; // waited for it in this field
            recorder.emulating();
            ib::boot::runField(m);
            recorder.emulated();
            if (session) session->field(m);
            showVersion(ib::native::mainMenuIn(m.bus.ram));
            if (!onlineLogged && online.finished()) {
                onlineLogged = true;
                if (diag) diag << "versao mais nova na internet: " << (online.newest().empty() ? "sem resposta" : online.newest()) << std::endl;
            }
            // A device access the native services do not name was served; the log keeps where.
            for (; outsideLogged < m.outsideAccesses.size(); ++outsideLogged) {
                const auto& o = m.outsideAccesses[outsideLogged];
                char text[96];
                std::snprintf(text, sizeof text, "acesso fora dos servicos nativos: bloco %08x, %s%u em %08x", o.block,
                              o.access.writing ? "escrita" : "leitura", o.access.width * 8, o.access.address);
                if (diag) diag << text << std::endl;
                recorder.error(text);
            }
            const auto produced = std::chrono::nanoseconds(int64_t((m.aica.samples - samplesBefore) * 1000000000ull / 44100));
            const auto period = produced.count() > 0 ? produced : std::chrono::duration_cast<std::chrono::nanoseconds>(field);
            // Write the card once the game has stopped writing for a second.
            if (cardSaver.field(card)) {
                if (session) {
                    session->save(card);
                    toDisk(*recordFolder / kSessionFile); // a card on the disk is always one the recording knows
                }
                if (!cardStore.save(card.flash)) card.dirty = false;
            }
#ifdef IB_HAS_VULKAN
            bool shown = presenter != nullptr;
            if (presenter && pace.show(deadline + period - clock::now())) {
                const double waitBefore = presenter->waitSeconds();
                shown = presenter->present(frameRgba.empty() ? nullptr : frameRgba.data(), uint32_t(frameRgba.empty() ? 0 : screenWidth),
                                           uint32_t(frameRgba.empty() ? 0 : screenHeight), frameContent, screenWide);
                monitor = nanoseconds(presenter->waitSeconds() - waitBefore);
                pace.waited(monitor);
            }
            if (!shown && presenter) recorder.error("a exibicao pelo Vulkan falhou; usado o GDI: " + presenter->problem());
            if (!shown) { presenter = nullptr; InvalidateRect(window, nullptr, FALSE); }
#else
            InvalidateRect(window, nullptr, FALSE);
#endif
            // Diagnostics (logs\illbleed.log): how the picture is shown, when that changes, and every 5 seconds the
            // emulated fields, the sound and the pictures per real second, and where the time went.
            std::string display = "GDI";
#ifdef IB_HAS_VULKAN
            if (presenter) display = "Vulkan (" + presenter->device() + "), " + presenter->mode();
#endif
            if (display != displayLogged) {
                displayLogged = display;
                if (diag) diag << "exibicao em uso: " << display << std::endl;
            }
            ++diagTurns;
            if (const auto now = clock::now(); now - diagStart >= std::chrono::seconds(5)) {
                const double seconds = std::chrono::duration<double>(now - diagStart).count();
#ifdef IB_HAS_SDL3
                const uint64_t queued = sound.framesQueued, dropped = sound.framesDropped, underruns = sound.underruns;
#else
                const uint64_t queued = 0, dropped = 0, underruns = 0;
#endif
                if (diag)
                    diag << "fields_per_s=" << double(m.bus.fields - diagFields) / seconds
                         << " samples_per_s=" << double(m.aica.samples - diagSamples) / seconds
                         << " audio_queued=" << queued << " audio_dropped=" << dropped << " underruns=" << underruns
                         << recorder.period(seconds) << " between_paused=" << betweenPace.pauses() << (betweenPace.on() ? "" : "(now)") << " drawing=" << (useVulkan ? "vulkan" : "software") << " software_pictures=" << softwareFrames
#ifdef IB_HAS_VULKAN
                         << " display_wait_ms=" << (presenter && diagTurns ? (presenter->waitSeconds() - diagWait) * 1000 / double(diagTurns) : 0.0)
                         << " display_rebuilds=" << (presenter ? presenter->rebuilds() : 0) << " display_skipped=" << pace.skipped()
#endif
                         << std::endl;
#ifdef IB_HAS_VULKAN
                if (presenter) diagWait = presenter->waitSeconds();
#endif
                diagTurns = 0;
                diagStart = now;
                diagFields = m.bus.fields;
                diagSamples = m.aica.samples;
            }
            if (settings.sixty)
                m.bus.renderMiddle = betweenPace.field(clock::now() - turn - monitor, nanoseconds(m.bus.renderWaitSeconds - drawingBefore), period);
            deadline += period;
            recorder.presented();
            const auto now = clock::now(), wanted = deadline;
            if (deadline > now) std::this_thread::sleep_until(deadline);
            else if (now - deadline > std::chrono::milliseconds(100)) deadline = now; // behind: do not catch up
            recorder.slept(wanted, counters(), picture());
        }
        } catch (const ib::legacy::ReturnToConsole&) {
            // The game's own exit (on the console, back to its menu): close as the window does.
            if (diag) diag << "o jogo pediu para sair" << std::endl;
            ended = ib::port::SessionEnd::GameExit;
            if (IsWindow(window)) DestroyWindow(window);
        } catch (const std::exception& error) {
            recorder.error(error.what());
            recorder.finish(picture());
            // What was played is kept: the recording says how it ended, and the saves go to the files.
            if (session) {
                try { endSession(ib::port::SessionEnd::Error, m.describe(error)); } catch (const std::exception&) {}
                saveAll();
            }
            throw;
        }
        recorder.finish(picture()); // closed while recording
        std::exception_ptr notRecorded; // the saves are kept first
        try { endSession(ended, {}); } catch (const std::exception&) { notRecorded = std::current_exception(); }
        saveAll();
#ifdef IB_HAS_VULKAN
        presenter = nullptr;
#endif
        if (notRecorded) std::rethrow_exception(notRecorded);
        return 0;
    } catch (const std::exception& error) {
        message(error.what());
        return 1;
    }
}

// SPDX-License-Identifier: MIT
#pragma once
// Player settings of the installed game (configuracoes.toml next to
// Illbleed.exe), written by the in-game menu and by the RecompLauncher
// settings page, and the saves location of the installation
// (instalacao.toml, written by the Builder). A small TOML subset: [section]
// headers and key = value lines with strings, integers and booleans.
#include <filesystem>
#include <string>

namespace ib::native {

struct GameSettings {
    enum class Window { Windowed, Fullscreen, Borderless };
    // [tela]
    Window window = Window::Windowed;
    bool vsync = false;      // wait for the monitor (FIFO) instead of mailbox
    bool smooth = true;      // linear scaling of the picture
    bool stretch = false;    // fill the window instead of keeping 4:3
    int windowHeight = 480;  // picture height of the window modes, one of kWindowHeights (width = 4/3)
    // [render]
    bool vulkan = true;      // Vulkan when available, software otherwise
    int scale = 1;           // internal resolution: 1 (640x480) to 4 (2560x1920), Vulkan only
    // [audio]
    int volume = 100;        // 0..100
    bool mute = false;
    // [controles]
    int deadZone = 24;       // analog stick, % of the travel that is ignored: 5..60

    static constexpr int kWindowHeights[] = {480, 720, 960, 1200, 1440};
    // The largest offered height that is not above `wanted` or `available` (480 at least).
    static int fitWindowHeight(int wanted, int available);

    bool operator==(const GameSettings&) const = default;

    // Missing file or keys keep the defaults; unknown keys are ignored.
    // Returns a message for each value that could not be read (empty when all are fine).
    std::string load(const std::filesystem::path& file);
    bool save(const std::filesystem::path& file) const;
    std::string text() const;
    bool parse(const std::string& text, std::string* problems = nullptr);
};

// Saves folder of the installation in `gameDir`: gameDir\save, or
// Documents\DC-Recomp\Illbleed\saves when instalacao.toml says "documentos".
std::filesystem::path savesFolder(const std::filesystem::path& gameDir);

} // namespace ib::native

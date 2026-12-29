// SPDX-License-Identifier: MIT
#pragma once
// Player settings of the installed game (configuracoes.toml next to
// Illbleed.exe), written by the in-game menu and by the RecompLauncher
// settings page, and the saves location of the installation
// (instalacao.toml, written by the Builder). The format is in toml_text.hpp.
#include "ib/language_packs.hpp"

#include <filesystem>
#include <string>

namespace ib::native {

// IB17.0: one game, two profiles. The edition only chooses the defaults of the settings the player never
// touched; it never changes the rules of the game, the saves or a value already in configuracoes.toml.
enum class Edition { Original, Remastered };

// What the Builder chose for the installation (instalacao.toml). Only the Builder writes it.
struct Installation {
    bool documents = false;                // saves in Documents\DC-Recomp\Illbleed\saves, else in the game folder
    Edition edition = Edition::Original;   // also when the file is older than the editions

    bool operator==(const Installation&) const = default;
    // Missing file or keys keep the defaults above; `problem` receives a value that could not be read.
    static Installation load(const std::filesystem::path& gameDir, std::string* problem = nullptr);
    static Installation parse(const std::string& text, std::string* problem = nullptr);
    std::string text() const;
};

struct GameSettings {
    enum class Window { Windowed, Fullscreen, Borderless };
    // The console's 4:3 picture, a 16:9 one that shows more of the world at the sides (IB17.3), or the 4:3 one stretched.
    enum class Shape { Original, Wide, Fill };
    // [tela]
    Window window = Window::Windowed;
    bool vsync = false;      // wait for the monitor (FIFO) instead of mailbox
    bool smooth = true;      // linear scaling of the picture
    Shape shape = Shape::Original;
    bool optionsLine = false; // "PC SETTINGS" in the game's OPTIONS screen (IB17.2), Vulkan only
    bool sixty = false;      // a picture between two of the game where it draws 30 per second (IB17.6)
    int windowHeight = 480;  // picture height of the window modes, one of kWindowHeights (the width follows the shape)
    // [render]
    bool vulkan = true;      // Vulkan when available, software otherwise
    int scale = 1;           // internal resolution: 1 (640x480) to 4 (2560x1920), Vulkan only
    int smoothing = 1;       // samples per pixel for smooth edges: 1 (off), 2, 4 or 8, Vulkan only (IB17.4)
    int textureFilter = 1;   // clear textures seen at an angle: 1 (the console's), 2, 4, 8 or 16, Vulkan only
    bool contactShadow = false; // soft shadow where things touch the floor and the walls, Vulkan only
    // [audio]
    int volume = 100;        // 0..100
    bool mute = false;
    // [controles]
    int deadZone = 24;       // analog stick, % of the travel that is ignored: 5..60
    // [versao]
    bool searchVersion = true; // ask GitHub for a newer version when the game opens; never inside RecompLauncher
    // [idioma]
    Language language = Language::English; // of the game's texts; without its pack, English

    static GameSettings defaults(Edition edition);
    // The picture as the edition starts with it; window mode, renderer, sound, controls and language stay.
    void usePictureOf(Edition edition);

    // The four values above chosen together (IB17.4). Custom: any other combination.
    enum class Quality { Original, Light, Medium, High, Custom };
    Quality quality() const;
    void useQuality(Quality quality); // Custom changes nothing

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

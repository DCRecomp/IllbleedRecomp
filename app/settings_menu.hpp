// SPDX-License-Identifier: MIT
#pragma once
// In-game settings menu (Esc, F1, F10 or the gamepad's Back button): Video, Sound and
// Controls pages over the paused picture. The model holds the pages and the
// values; drawMenu() renders it into the frame with GDI text, so it works with
// both the Vulkan and the GDI presentation. Changes go to configuracoes.toml
// and controles.txt; the renderer choice applies on the next start.
#include "ib/game_settings.hpp"
#include "ib/input_map.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace ib::app {

enum class MenuKey { Up, Down, Left, Right, Confirm, Back };

class SettingsMenu {
public:
    SettingsMenu(native::GameSettings& settings, native::InputMap& controls, bool portuguese);

    // What works on this machine now; options without effect say so instead of changing.
    struct Support {
        bool vulkanRender = true;  // the game is drawn by Vulkan
        bool vulkanWindow = true;  // the window is shown by Vulkan
        int windowHeight = 1 << 30; // largest window picture that fits the monitor
        native::Edition edition = native::Edition::Original; // whose defaults the Video page restores
        int samples = 8, anisotropy = 16; // the most that the card has; 1: it has none
        bool launcher = false; // RecompLauncher looks for new versions, not the game
        std::vector<native::LanguagePack> languages; // the packs that can be chosen besides English
        bool languageRefused = false; // the chosen pack is there, and the game shows none of its texts
        native::Language playedLanguage = native::Language::English; // the one of the game that is open
        bool sixtyPaused = false; // the pictures between two of the game wait: this PC did not keep up (BetweenPace)
    };
    void setSupport(const Support& support) { support_ = support; }

    bool isOpen() const { return open_; }
    void open();
    void close();
    void press(MenuKey key);

    // Rebinding: while capturing, the next key or gamepad input becomes the
    // binding of the selected action (Esc cancels).
    bool capturing() const { return capturing_; }
    void capture(const native::Binding& input);
    void cancelCapture() { capturing_ = false; }

    // Changes since the last call (the caller applies and saves them).
    bool takeSettingsChange();
    bool takeControlsChange();
    bool rendererChanged() const { return settings_.vulkan != startVulkan_; }
    // "Quit the game" was chosen.
    bool quitRequested() const { return quit_; }

    struct Row {
        std::wstring label, value;
        bool selected = false, header = false;
    };
    std::wstring title() const;
    std::vector<Row> rows() const;
    std::wstring hint() const; // one or two lines

private:
    enum class Page { Main, Video, Quality, Sound, Controls, Quit };
    struct Item;
    std::vector<Item> items() const;
    std::wstring L(const wchar_t* pt, const wchar_t* en) const { return portuguese_ ? pt : en; }
    std::wstring bindingText(native::Action a) const;
    std::wstring qualityName() const;
    const native::LanguagePack* languagePack() const; // the chosen one; nothing: the game is in English
    std::wstring languageName() const;

    native::GameSettings& settings_;
    native::InputMap& controls_;
    bool portuguese_;
    bool open_ = false, capturing_ = false, settingsDirty_ = false, controlsDirty_ = false;
    bool startVulkan_;
    bool quit_ = false;
    Page page_ = Page::Main;
    int selected_ = 0, mainRow_ = 0, videoRow_ = 0; // the last two: where those pages go back to
    void show(Page page);
    native::Action captureAction_ = native::Action::Start;
    Support support_;
};

// Draws the menu over `rgba` (byte order R, G, B, A; width x height), dimming the picture.
void drawMenu(const SettingsMenu& menu, std::vector<uint32_t>& rgba, int width, int height);

// Display name of an input for the controls page.
std::wstring inputName(const native::Binding& b, bool portuguese);

} // namespace ib::app

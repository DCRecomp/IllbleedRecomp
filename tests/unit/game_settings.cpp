// SPDX-License-Identifier: MIT
// Player settings: file values, picture area, button layouts, the inputs held
// when the menu closes and, on Windows, the pages of the in-game menu.
#include "ib/game_settings.hpp"
#include "ib/input_map.hpp"
#include "ib/picture_area.hpp"
#ifdef _WIN32
#include "settings_menu.hpp"
#endif

#include <iostream>
#include <string>

using namespace ib::native;

namespace {
int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

void testFile() {
    // A file from 0.14.5 has none of the new keys: everything stays as it was.
    GameSettings old;
    check(old.parse("[tela]\nmodo = \"tela_cheia\"\nvsync = true\n[audio]\nvolume = 40\n"), "0.14.5 file is accepted");
    check(old.shape == GameSettings::Shape::Original && old.windowHeight == 480 && old.deadZone == 24, "missing keys keep the old behaviour");
    check(old.window == GameSettings::Window::Fullscreen && old.vsync && old.volume == 40, "known keys are read");

    GameSettings s;
    s.window = GameSettings::Window::Borderless;
    s.shape = GameSettings::Shape::Wide;
    s.windowHeight = 1200;
    s.deadZone = 35;
    s.optionsLine = true;
    s.sixty = true;
    GameSettings back;
    check(back.parse(s.text()) && back == s, "text() and parse() round trip");
    for (auto shape : {GameSettings::Shape::Fill, GameSettings::Shape::Original, GameSettings::Shape::Wide}) {
        s.shape = shape;
        check(back.parse(s.text()) && back.shape == shape, "every shape round trips");
    }
    check(s.text().find("tamanho = \"1600x1200\"") != std::string::npos, "size is written as width x height");
    for (int h : GameSettings::kWindowHeights) {
        s.windowHeight = h;
        check(back.parse(s.text()) && back.windowHeight == h, "every offered size round trips");
    }

    GameSettings bad;
    std::string problems;
    check(!bad.parse("[tela]\nquadros_60 = 120\nproporcao = \"21:9\"\ntamanho = \"800x600\"\n[controles]\nzona_morta = x\n", &problems), "bad values are reported");
    check(bad == GameSettings{}, "bad values change nothing");
    for (const char* key : {"tela/quadros_60: 120", "tela/proporcao: 21:9", "tela/tamanho: 800x600", "controles/zona_morta: x"})
        check(problems.find(key) != std::string::npos, std::string("reported: ") + key);
    check(bad.parse("[controles]\nzona_morta = 0\n") && bad.deadZone == 5, "dead zone lower limit");
    check(bad.parse("[controles]\nzona_morta = 100\n") && bad.deadZone == 60, "dead zone upper limit");

    check(GameSettings::fitWindowHeight(1440, 1000) == 960, "size reduced to the monitor");
    check(GameSettings::fitWindowHeight(960, 960) == 960 && GameSettings::fitWindowHeight(960, 959) == 720, "exact limit");
    check(GameSettings::fitWindowHeight(720, 5000) == 720, "never above the choice");
    check(GameSettings::fitWindowHeight(1440, 100) == 480, "480 at least");
}

void testVersion() {
    GameSettings s, back;
    check(s.searchVersion && GameSettings::defaults(Edition::Remastered).searchVersion, "looking for a new version starts on in both editions");
    check(back.parse("[tela]\nvsync = true\n") && back.searchVersion, "a file from before the key keeps it on");
    s.searchVersion = false;
    check(back.parse(s.text()) && back == s && !back.searchVersion, "turned off, it stays off");
    s.usePictureOf(Edition::Remastered);
    check(!s.searchVersion, "the picture of the edition does not turn it on");
    std::string problems;
    check(!back.parse("[versao]\nprocurar = talvez\n", &problems) && !back.searchVersion && problems == "versao/procurar: talvez\n", "a bad value is reported");
}

void testLanguage() {
    GameSettings s, back;
    check(s.language == Language::English && GameSettings::defaults(Edition::Remastered).language == Language::English, "the game starts in English");
    check(back.parse("[tela]\nvsync = true\n") && back.language == Language::English, "a file from before the key is English");
    for (const auto& l : languages()) {
        s.language = l.language;
        check(back.parse(s.text()) && back == s, std::string("round trip: ") + l.tag);
    }
    s.usePictureOf(Edition::Remastered);
    check(s.language == Language::Chinese, "the picture of the edition does not change the language");
    std::string problems;
    check(!back.parse("[idioma]\njogo = \"klingon\"\n", &problems) && problems == "idioma/jogo: klingon\n", "an unknown language is reported");
    check(!GameSettings{}.parse("[idioma]\njogo = \n"), "and so is an empty one");
}

void testQuality() {
    using Q = GameSettings::Quality;
    GameSettings s, back;
    check(s.quality() == Q::Original && s.smoothing == 1 && s.textureFilter == 1 && !s.contactShadow, "the start is the console's picture");
    for (const Q q : {Q::Light, Q::Medium, Q::High, Q::Original}) {
        s.useQuality(q);
        check(s.quality() == q, "each level is recognised");
        check(back.parse(s.text()) && back == s, "each level round trips");
    }
    s.volume = 35;
    s.deadZone = 40;
    s.window = GameSettings::Window::Borderless;
    const GameSettings before = s;
    s.useQuality(Q::High);
    check(s.contactShadow && s.scale == 3 && s.smoothing == 4 && s.textureFilter == 16, "the highest level");
    s.useQuality(Q::Original);
    check(s == before, "a level changes the picture only");
    s.useQuality(Q::Medium);
    s.textureFilter = 2;
    check(s.quality() == Q::Custom, "another combination is a custom one");
    const GameSettings mine = s;
    s.useQuality(Q::Custom);
    check(s == mine, "custom changes nothing");
    check(back.parse(s.text()) && back == s, "a custom one round trips");
    check(GameSettings::defaults(Edition::Remastered).quality() == Q::Medium, "the Remastered edition starts at medium");
    check(GameSettings::defaults(Edition::Original).quality() == Q::Original, "the Original edition starts at original");

    GameSettings bad;
    std::string problems;
    check(!bad.parse("[render]\nsuavizacao = 3\nfiltro_texturas = 32\nsombra_contato = talvez\n", &problems) && bad == GameSettings{},
          "bad values change nothing");
    for (const char* key : {"render/suavizacao: 3", "render/filtro_texturas: 32", "render/sombra_contato: talvez"})
        check(problems.find(key) != std::string::npos, std::string("reported: ") + key);
    // A file from before these keys, with the resolution the player chose.
    check(bad.parse("[render]\nescala = 4\n") && bad.scale == 4 && bad.smoothing == 1 && !bad.contactShadow, "an older file keeps its picture");
}

void testEditions() {
    // An installation from before the editions is the Original one, with the values it had.
    check(Installation::parse("saves = \"documentos\"\n") == Installation{true, Edition::Original}, "older installation");
    check(Installation::parse("") == Installation{}, "empty file");
    for (const bool documents : {false, true})
        for (const Edition e : {Edition::Original, Edition::Remastered}) {
            std::string problem;
            const Installation i{documents, e};
            check(Installation::parse(i.text(), &problem) == i && problem.empty(), "installation round trip");
        }
    std::string problem;
    check(Installation::parse("saves = \"documentos\"\nedicao = \"deluxe\"\n", &problem) == Installation{true, Edition::Original} &&
              problem == "edicao: deluxe\n", "an unknown edition is the Original one, reported");

    check(GameSettings::defaults(Edition::Original) == GameSettings{}, "the Original edition keeps the defaults");
    const auto better = GameSettings::defaults(Edition::Remastered);
    check(better.scale == 2 && better.windowHeight == 960, "the Remastered edition starts with a sharper picture");
    check(better.optionsLine && !GameSettings{}.optionsLine, "the OPTIONS line starts on only in the Remastered edition");
    check(better.sixty && !GameSettings{}.sixty, "60 pictures per second start on only in the Remastered edition");
    // A Remastered installation from before the 60 pictures per second gets them, and the player's choice stays.
    for (const char* chosen : {"", "quadros_60 = false\n", "quadros_60 = true\n"}) {
        auto s = better;
        auto o = GameSettings::defaults(Edition::Original);
        const std::string file = std::string("[tela]\nvsync = true\n") + chosen;
        check(s.parse(file) && o.parse(file), "a file with or without the choice");
        check(s.sixty == (std::string(chosen) != "quadros_60 = false\n") && o.sixty == (std::string(chosen) == "quadros_60 = true\n"),
              "the choice of the player, else the one of the edition");
    }
    // Changing the edition changes nothing that is already in the player's file.
    GameSettings mine;
    mine.volume = 30;
    auto after = better;
    check(after.parse(mine.text()) && after == mine, "the player's settings win over the edition");
}

void testArea() {
    check(pictureArea(1920, 1080, false) == PictureArea{240, 0, 1440, 1080}, "wide window: bars at the sides");
    check(pictureArea(600, 800, false) == PictureArea{0, 175, 600, 450}, "tall window: bars above and below");
    check(pictureArea(1280, 960, false) == PictureArea{0, 0, 1280, 960}, "4:3 window: no bars");
    check(pictureArea(1920, 1080, true) == PictureArea{0, 0, 1920, 1080}, "fill uses the whole window");
    check(pictureArea(1920, 1080, false, true) == PictureArea{0, 0, 1920, 1080}, "16:9 picture in a 16:9 window: no bars");
    check(pictureArea(1280, 960, false, true) == PictureArea{0, 120, 1280, 720}, "16:9 picture in a 4:3 window: bars above and below");
    check(pictureArea(1280, 960, true, true) == PictureArea{0, 0, 1280, 960}, "fill ignores the shape");
    const int heights[] = {480, 720, 1440}, wides[] = {854, 1280, 2560}, normals[] = {640, 960, 1920};
    for (int i = 0; i < 3; ++i) {
        check(pictureWidth(heights[i], true) == wides[i] && pictureWidth(heights[i], false) == normals[i], "window width for a height");
        const auto a = pictureArea(wides[i], heights[i], false, true);
        check(a.height == heights[i] && wides[i] - a.width <= 1, "a window made for 16:9 has no bars");
    }
    check(pictureArea(0, 0, false) == PictureArea{} && pictureArea(-3, -5, true) == PictureArea{}, "minimised window");
}

ib::port::PadState pressed(const InputMap& map, PadInput button) {
    InputSnapshot in;
    in.gamepad = true;
    in.buttons[size_t(button)] = true;
    return map.map(in);
}

void testLayouts() {
    InputMap map = InputMap::defaults();
    check(map.buttonLayout() == ButtonLayout::Standard, "defaults are the standard layout");
    map.setButtonLayout(ButtonLayout::Swapped);
    check(map.buttonLayout() == ButtonLayout::Swapped, "swapped is recognised");
    check(pressed(map, PadInput::South).buttons == ib::port::PadB && pressed(map, PadInput::East).buttons == ib::port::PadA, "A and B swapped");
    check(pressed(map, PadInput::West).buttons == ib::port::PadY && pressed(map, PadInput::North).buttons == ib::port::PadX, "X and Y swapped");
    InputSnapshot z;
    z.keys['Z'] = true;
    check(map.map(z).buttons == ib::port::PadA, "the keyboard keeps its keys");
    InputMap loaded;
    std::string error;
    check(loaded.load(map.save(), error) && loaded.buttonLayout() == ButtonLayout::Swapped, "layout survives controles.txt");
    map.bind(Action::A, {{Binding::Kind::Button, uint16_t(PadInput::LeftShoulder)}});
    check(map.buttonLayout() == ButtonLayout::Custom, "another button is a custom layout");
    const auto before = map.save();
    map.setButtonLayout(ButtonLayout::Custom);
    check(map.save() == before, "custom changes nothing");
    map.setButtonLayout(ButtonLayout::Standard);
    check(map.buttonLayout() == ButtonLayout::Standard, "back to standard");
    check(map.bindings(Action::Start) == InputMap::defaults().bindings(Action::Start), "other actions untouched");
}

void testHeld() {
    HeldInputs held;
    InputSnapshot in;
    in.keys[13] = true;
    in.buttons[size_t(PadInput::South)] = true;
    held.hold(in);
    InputSnapshot now = in;
    now.keys['Z'] = true;
    held.filter(now);
    check(!now.keys[13] && !now.buttons[size_t(PadInput::South)], "the press that closed the menu is hidden");
    check(now.keys['Z'], "a new press passes");
    now = in;
    held.filter(now);
    check(!now.keys[13], "still hidden while held");
    now = InputSnapshot{};
    held.filter(now); // released
    now = in;
    held.filter(now);
    check(now.keys[13] && now.buttons[size_t(PadInput::South)], "the next press reaches the game");
}

#ifdef _WIN32
using ib::app::MenuKey;
using ib::app::SettingsMenu;

struct Fixture {
    GameSettings settings;
    InputMap controls = InputMap::defaults();
    SettingsMenu menu{settings, controls, false};
    Fixture() { menu.open(); }
    std::wstring value(const std::wstring& label) const {
        for (const auto& r : menu.rows()) if (r.label == label) return r.value;
        return L"(missing)";
    }
    std::wstring selected() const {
        for (const auto& r : menu.rows()) if (r.selected) return r.label;
        return {};
    }
    void go(const std::wstring& label) {
        for (size_t i = 0; i < menu.rows().size() && selected() != label; ++i) menu.press(MenuKey::Down);
        check(selected() == label, "row exists");
    }
    void enter(const std::wstring& label) { go(label); menu.press(MenuKey::Confirm); }
};

void testMenu() {
    {   // A new version: the player can turn the search off; in the launcher it is the launcher's.
        Fixture f;
        const wchar_t* const row = L"Look for a new version online";
        f.go(row);
        check(f.value(row) == L"on", "the search starts on");
        f.menu.press(MenuKey::Confirm);
        check(!f.settings.searchVersion && f.value(row) == L"off" && f.menu.takeSettingsChange(), "turned off");
        SettingsMenu::Support support;
        support.launcher = true;
        f.menu.setSupport(support);
        f.menu.press(MenuKey::Right);
        check(!f.settings.searchVersion && f.value(row) == L"done by the launcher" && !f.menu.takeSettingsChange(), "no effect in the launcher");
    }
    {   // The game's language: English and the packs that are there.
        Fixture f;
        const wchar_t* const row = L"Game language";
        f.go(row);
        const auto plain = f.menu.hint();
        check(f.value(row) == L"English (no other one installed)", "without packs the game is in English");
        f.menu.press(MenuKey::Right);
        f.menu.press(MenuKey::Confirm);
        check(f.settings.language == Language::English && !f.menu.takeSettingsChange(), "and there is nothing to choose");
        SettingsMenu::Support support;
        support.languages = {{Language::Portuguese, "1", false, {}}, {Language::Japanese, "1", true, {}}};
        f.menu.setSupport(support);
        check(f.value(row) == L"English" && f.menu.hint() == plain, "English needs no mark");
        f.menu.press(MenuKey::Right);
        check(f.settings.language == Language::Portuguese && f.value(row) == L"Brazilian Portuguese (not reviewed)" && f.menu.takeSettingsChange(), "a pack");
        check(f.menu.hint().find(L"not reviewed by a native speaker.\n") != std::wstring::npos, "the mark in full below");
        f.menu.press(MenuKey::Down);
        check(f.menu.hint() == plain, "only on its row");
        f.menu.press(MenuKey::Up);
        f.menu.press(MenuKey::Right);
        check(f.settings.language == Language::Japanese && f.value(row) == L"Japanese" && f.menu.hint().find(L"reviewed") == std::wstring::npos, "a reviewed one");
        check(f.menu.hint().find(L"next time") != std::wstring::npos, "the game that is open stays in its language");
        support.playedLanguage = Language::Japanese;
        f.menu.setSupport(support);
        check(f.menu.hint() == plain, "nothing to say of the language that is on");
        support.playedLanguage = Language::English;
        f.menu.setSupport(support);
        f.menu.press(MenuKey::Right);
        check(f.settings.language == Language::English, "around to English");
        f.menu.press(MenuKey::Left);
        check(f.settings.language == Language::Japanese, "and back");
        support.languageRefused = true;
        f.menu.setSupport(support);
        check(f.value(row) == L"Japanese (unusable pack: in English)" && f.menu.hint() == plain, "a pack for another disc");
        f.settings.language = Language::Russian;
        check(f.value(row) == L"Russian (no pack: in English)" && f.menu.hint() == plain, "the choice stays without its pack");
        f.menu.press(MenuKey::Left);
        check(f.settings.language == Language::English, "and the next one is English");
    }
    {   // Quit asks first, and "no" is the default answer.
        Fixture f;
        f.enter(L"Quit to desktop");
        check(!f.menu.quitRequested(), "one press does not quit");
        f.menu.press(MenuKey::Confirm);
        check(!f.menu.quitRequested() && f.menu.isOpen() && f.selected() == L"Quit to desktop", "the default answer goes back to its row");
        f.menu.press(MenuKey::Confirm);
        f.menu.press(MenuKey::Back);
        check(!f.menu.quitRequested() && f.menu.isOpen(), "Esc does not quit");
        f.menu.press(MenuKey::Confirm);
        f.enter(L"Yes, quit");
        check(f.menu.quitRequested(), "yes quits");
    }
    {   // Window size: only what fits, and not in fullscreen.
        Fixture f;
        f.menu.setSupport({true, true, 1000});
        f.enter(L"Video");
        f.go(L"Window size");
        for (int i = 0; i < 8; ++i) f.menu.press(MenuKey::Right);
        check(f.settings.windowHeight == 960 && f.value(L"Window size") == L"1280x960", "stops at the monitor");
        for (int i = 0; i < 8; ++i) f.menu.press(MenuKey::Left);
        check(f.settings.windowHeight == 480, "stops at 640x480");
        check(f.menu.takeSettingsChange() && !f.menu.takeSettingsChange(), "one change is reported once");
        f.settings.window = GameSettings::Window::Fullscreen;
        f.menu.press(MenuKey::Right);
        check(f.settings.windowHeight == 480 && f.value(L"Window size") == L"window only" && !f.menu.takeSettingsChange(), "no effect in fullscreen");
        f.go(L"Aspect ratio");
        f.menu.press(MenuKey::Right);
        check(f.settings.shape == GameSettings::Shape::Wide && f.menu.takeSettingsChange(), "aspect ratio changes");
        f.settings.window = GameSettings::Window::Windowed;
        f.settings.windowHeight = 720;
        check(f.value(L"Window size") == L"1280x720", "the size shown follows the shape");
        f.menu.press(MenuKey::Right);
        check(f.settings.shape == GameSettings::Shape::Fill && f.value(L"Window size") == L"960x720", "then the stretched picture");
        f.menu.press(MenuKey::Right);
        check(f.settings.shape == GameSettings::Shape::Original, "and the original again");
    }
    {   // The installed edition's picture, on request, without touching the rest.
        Fixture f;
        SettingsMenu::Support support;
        support.edition = Edition::Remastered;
        f.menu.setSupport(support);
        f.settings.volume = 30;
        f.settings.deadZone = 40;
        f.settings.shape = GameSettings::Shape::Fill;
        f.settings.window = GameSettings::Window::Borderless;
        f.enter(L"Video");
        f.enter(L"Use the Remastered defaults");
        auto expected = GameSettings::defaults(Edition::Remastered);
        expected.volume = 30;
        expected.deadZone = 40;
        expected.window = GameSettings::Window::Borderless;
        check(f.settings == expected && f.menu.takeSettingsChange(), "the picture of the edition, and nothing else");
        support.edition = Edition::Original;
        f.menu.setSupport(support);
        f.enter(L"Use the Original defaults");
        check(f.settings.scale == 1 && f.settings.volume == 30, "back to the Original picture");
    }
    {   // Options without effect say so and do not change.
        Fixture f;
        f.menu.setSupport({false, false, 1000});
        f.enter(L"Video");
        const GameSettings before = f.settings;
        const auto none = [&](const wchar_t* row) {
            f.go(row);
            f.menu.press(MenuKey::Right);
            check(f.value(row) == L"Vulkan only", "shown as Vulkan only");
        };
        for (const wchar_t* row : {L"VSync", L"Picture scaling", L"PC SETTINGS in the OPTIONS menu"}) none(row);
        check(f.value(L"Picture quality") == L"Vulkan only  >", "and the quality page too");
        f.go(L"60 frames per second"); // drawn by software too
        f.menu.press(MenuKey::Confirm);
        check(f.settings.sixty != before.sixty && f.menu.takeSettingsChange(), "60 pictures per second need no Vulkan");
        f.menu.press(MenuKey::Confirm);
        f.menu.takeSettingsChange();
        f.enter(L"Picture quality");
        for (const wchar_t* row : {L"Quality", L"Internal resolution", L"Edge smoothing", L"Texture sharpness at an angle", L"Contact shadow"}) none(row);
        check(f.settings == before && !f.menu.takeSettingsChange(), "nothing changed without Vulkan");
    }
    {   // 60 pictures per second: on and off in both editions, and nothing else moves with it.
        for (const Edition e : {Edition::Original, Edition::Remastered}) {
            Fixture f;
            f.settings = GameSettings::defaults(e);
            const GameSettings before = f.settings;
            f.enter(L"Video");
            f.go(L"60 frames per second");
            check(f.value(L"60 frames per second") == (before.sixty ? L"on" : L"off"), "the start of the edition");
            f.menu.press(MenuKey::Confirm);
            check(f.settings.sixty != before.sixty && f.menu.takeSettingsChange(), "one press changes it");
            f.menu.press(MenuKey::Left);
            check(f.settings == before && f.menu.takeSettingsChange(), "and another changes it back");
        }
    }
    {   // Picture quality: the levels, and each part on its own.
        Fixture f;
        f.enter(L"Video");
        check(f.value(L"Picture quality") == L"original  >", "the Video page shows the level");
        f.enter(L"Picture quality");
        f.go(L"Quality");
        for (const wchar_t* level : {L"light", L"medium", L"high", L"original"}) {
            f.menu.press(MenuKey::Right);
            check(f.value(L"Quality") == level && f.menu.takeSettingsChange(), "the levels in order");
        }
        f.menu.press(MenuKey::Left);
        check(f.settings.quality() == GameSettings::Quality::High && f.value(L"Contact shadow") == L"on" && f.value(L"Edge smoothing") == L"4x" &&
                  f.value(L"Texture sharpness at an angle") == L"16x" && f.value(L"Internal resolution") == L"3x (1920x1440)", "high sets every part");
        f.go(L"Edge smoothing");
        f.menu.press(MenuKey::Right);
        f.menu.press(MenuKey::Right);
        check(f.settings.smoothing == 8 && f.value(L"Quality") == L"custom", "stops at 8 and becomes custom");
        for (int i = 0; i < 6; ++i) f.menu.press(MenuKey::Left);
        check(f.settings.smoothing == 1 && f.value(L"Edge smoothing") == L"off", "down to off");
        f.go(L"Contact shadow");
        f.menu.press(MenuKey::Confirm);
        check(!f.settings.contactShadow, "the shadow is turned off");
        f.go(L"Quality");
        f.menu.press(MenuKey::Left);
        check(f.settings.quality() == GameSettings::Quality::High, "from custom, down goes to high");
        f.menu.press(MenuKey::Back);
        check(f.selected() == L"Picture quality" && f.value(L"Picture quality") == L"high  >", "back to its row in the Video page");
        f.menu.press(MenuKey::Back);
        check(f.selected() == L"Video" && f.menu.isOpen(), "and then to the first page");
        // A card with less: what it has is shown, and the rest says so.
        SettingsMenu::Support support;
        support.samples = 4;
        support.anisotropy = 1;
        f.menu.setSupport(support);
        f.settings.smoothing = 8;
        f.enter(L"Video");
        f.enter(L"Picture quality");
        f.menu.takeSettingsChange();
        check(f.value(L"Edge smoothing") == L"4x" && f.value(L"Texture sharpness at an angle") == L"not on this card", "the limits of the card");
        f.go(L"Texture sharpness at an angle");
        f.menu.press(MenuKey::Left);
        check(f.settings.textureFilter == 16 && !f.menu.takeSettingsChange(), "what the card does not have is not changed");
        f.go(L"Edge smoothing");
        f.menu.press(MenuKey::Left);
        check(f.settings.smoothing == 2, "it goes down from what is shown");
    }
    {   // Controls: layout, dead zone, and rebinding the chosen action.
        Fixture f;
        f.enter(L"Controls");
        f.go(L"Gamepad buttons");
        f.menu.press(MenuKey::Right);
        check(f.controls.buttonLayout() == ButtonLayout::Swapped && f.menu.takeControlsChange(), "layout changes");
        f.go(L"Stick dead zone");
        f.menu.press(MenuKey::Right);
        check(f.settings.deadZone == 25, "24 goes up to 25");
        f.settings.deadZone = 24;
        f.menu.press(MenuKey::Left);
        check(f.settings.deadZone == 20, "24 goes down to 20");
        for (int i = 0; i < 20; ++i) f.menu.press(MenuKey::Left);
        check(f.settings.deadZone == 5, "dead zone lower limit in the menu");
        for (int i = 0; i < 20; ++i) f.menu.press(MenuKey::Right);
        check(f.settings.deadZone == 60, "dead zone upper limit in the menu");
        f.enter(L"Trigger R");
        check(f.menu.capturing(), "waits for the new input");
        f.menu.capture({Binding::Kind::Key, uint16_t('P')});
        const auto& r = f.controls.bindings(Action::TriggerR);
        check(!f.menu.capturing() && r.size() == 2 && r[0] == Binding{Binding::Kind::Key, uint16_t('P')} &&
                  r[1] == InputMap::defaults().bindings(Action::TriggerR)[1], "the chosen action gets the key and keeps the gamepad");
        check(f.controls.bindings(Action::Start) == InputMap::defaults().bindings(Action::Start), "no other action changes");
        f.enter(L"Restore defaults");
        check(f.controls.save() == InputMap::defaults().save() && f.settings.deadZone == 24, "restore defaults");
        f.menu.press(MenuKey::Back);
        check(f.selected() == L"Controls", "back to the same row");
    }
}
#endif
} // namespace

int main() {
    testFile();
    testVersion();
    testLanguage();
    testQuality();
    testEditions();
    testArea();
    testLayouts();
    testHeld();
#ifdef _WIN32
    testMenu();
#endif
    if (!failures) std::cout << "game settings ok\n";
    return failures ? 1 : 0;
}

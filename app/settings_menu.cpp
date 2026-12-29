// SPDX-License-Identifier: MIT
#include "settings_menu.hpp"
#include "ib/picture_area.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <functional>

namespace ib::app {
namespace {
using native::Action;
using native::Binding;
using W = native::GameSettings::Window;
using S = native::GameSettings::Shape;
using Q = native::GameSettings::Quality;

struct ActionRow { Action action; const wchar_t* pt; const wchar_t* en; };
constexpr ActionRow kActions[] = {
    {Action::Start, L"Start", L"Start"}, {Action::A, L"A", L"A"}, {Action::B, L"B", L"B"}, {Action::X, L"X", L"X"},
    {Action::Y, L"Y", L"Y"}, {Action::Up, L"Direcional cima", L"D-pad up"}, {Action::Down, L"Direcional baixo", L"D-pad down"},
    {Action::Left, L"Direcional esquerda", L"D-pad left"}, {Action::Right, L"Direcional direita", L"D-pad right"},
    {Action::StickUp, L"Analógico cima", L"Stick up"}, {Action::StickDown, L"Analógico baixo", L"Stick down"},
    {Action::StickLeft, L"Analógico esquerda", L"Stick left"}, {Action::StickRight, L"Analógico direita", L"Stick right"},
    {Action::TriggerL, L"Gatilho L", L"Trigger L"}, {Action::TriggerR, L"Gatilho R", L"Trigger R"},
};
} // namespace

// One line of the current page: its text, its value and what Left/Right/Confirm do.
struct SettingsMenu::Item {
    std::wstring label, value;
    std::function<void(int)> change;  // -1 / +1 (Left/Right); Confirm uses +1
    std::function<void()> confirm;    // when set, Confirm calls this instead
    bool header = false;
};

SettingsMenu::SettingsMenu(native::GameSettings& settings, native::InputMap& controls, bool portuguese)
    : settings_(settings), controls_(controls), portuguese_(portuguese), startVulkan_(settings.vulkan) {}

void SettingsMenu::open() {
    open_ = true;
    page_ = Page::Main;
    selected_ = mainRow_ = videoRow_ = 0;
    capturing_ = false;
}

void SettingsMenu::show(Page page) {
    if (page_ == Page::Main) { mainRow_ = selected_; videoRow_ = 0; }
    if (page_ == Page::Video) videoRow_ = selected_;
    page_ = page;
    selected_ = page == Page::Main ? mainRow_ : page == Page::Video ? videoRow_ : 0;
}

void SettingsMenu::close() {
    open_ = false;
    capturing_ = false;
}

std::wstring inputName(const Binding& b, bool pt) {
    switch (b.kind) {
    case Binding::Kind::Key: {
        const UINT scan = MapVirtualKeyW(b.code, MAPVK_VK_TO_VSC);
        LONG lparam = LONG(scan << 16);
        switch (b.code) { // keys whose names need the extended bit
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_PRIOR: case VK_NEXT: case VK_HOME: case VK_END:
        case VK_INSERT: case VK_DELETE: lparam |= 1 << 24; break;
        default: break;
        }
        wchar_t name[64] = {};
        if (GetKeyNameTextW(lparam, name, 64) > 0) return std::wstring(pt ? L"Tecla " : L"Key ") + name;
        return (pt ? L"Tecla " : L"Key ") + std::to_wstring(b.code);
    }
    case Binding::Kind::Button: {
        static const wchar_t* const names[] = {L"A", L"B", L"X", L"Y", L"Back", L"Guide", L"Start", L"L3", L"R3", L"LB",
                                               L"RB", L"D-pad ↑", L"D-pad ↓", L"D-pad ←", L"D-pad →"};
        const std::wstring n = b.code < std::size(names) ? names[b.code] : std::to_wstring(b.code);
        return (pt ? L"Botão " : L"Button ") + n;
    }
    default: {
        static const wchar_t* const axes[] = {L"LX", L"LY", L"RX", L"RY", L"LT", L"RT"};
        const std::wstring n = b.code < std::size(axes) ? axes[b.code] : std::to_wstring(b.code);
        if (b.code >= 4) return (pt ? L"Gatilho " : L"Trigger ") + n;
        return (pt ? L"Eixo " : L"Axis ") + n + (b.kind == Binding::Kind::AxisPositive ? L"+" : L"-");
    }
    }
}

std::wstring SettingsMenu::bindingText(Action a) const {
    std::wstring out;
    for (const auto& b : controls_.bindings(a)) {
        if (!out.empty()) out += L", ";
        out += inputName(b, portuguese_);
    }
    return out.empty() ? L"—" : out;
}

std::wstring SettingsMenu::qualityName() const {
    switch (settings_.quality()) {
    case Q::Original: return L(L"original", L"original");
    case Q::Light: return L(L"leve", L"light");
    case Q::Medium: return L(L"média", L"medium");
    case Q::High: return L(L"alta", L"high");
    default: return L(L"personalizada", L"custom");
    }
}

const native::LanguagePack* SettingsMenu::languagePack() const {
    for (const auto& pack : support_.languages) if (pack.language == settings_.language) return &pack;
    return nullptr;
}

std::wstring SettingsMenu::languageName() const {
    const auto& info = native::languageInfo(settings_.language);
    const std::wstring name = portuguese_ ? info.pt : info.en;
    if (settings_.language == native::Language::English)
        return support_.languages.empty() ? name + L(L" (nenhum outro instalado)", L" (no other one installed)") : name;
    const auto* pack = languagePack();
    if (!pack) return name + L(L" (sem o pacote: em inglês)", L" (no pack: in English)");
    if (support_.languageRefused) return name + L(L" (o pacote não serve: em inglês)", L" (unusable pack: in English)");
    return pack->reviewed ? name : name + L(L" (não revisado)", L" (not reviewed)");
}

std::vector<SettingsMenu::Item> SettingsMenu::items() const {
    auto* self = const_cast<SettingsMenu*>(this);
    std::vector<Item> list;
    auto go = [self](Page p) {
        return [self, p] { self->show(p); };
    };
    auto back = [&](Page p) { list.push_back({L(L"Voltar", L"Back"), L"", nullptr, go(p)}); };
    auto onOff = [&](bool v) { return v ? L(L"ligado", L"on") : L(L"desligado", L"off"); };
    switch (page_) {
    case Page::Main:
        list.push_back({L(L"Vídeo", L"Video"), L">", nullptr, go(Page::Video)});
        list.push_back({L(L"Som", L"Sound"), L">", nullptr, go(Page::Sound)});
        list.push_back({L(L"Controles", L"Controls"), L">", nullptr, go(Page::Controls)});
        list.push_back({L(L"Idioma do jogo", L"Game language"), languageName(), [self](int d) {
                            // English and the packs, in a circle. A choice without its pack is not in it: English comes next.
                            std::vector<native::Language> all{native::Language::English};
                            for (const auto& pack : self->support_.languages) all.push_back(pack.language);
                            const auto now = std::find(all.begin(), all.end(), self->settings_.language);
                            const int n = int(all.size());
                            const auto next = now == all.end() ? all[0] : all[size_t((int(now - all.begin()) + d + n) % n)];
                            if (next == self->settings_.language) return;
                            self->settings_.language = next;
                            self->settingsDirty_ = true;
                        }});
        list.push_back({L(L"Procurar versão nova na internet", L"Look for a new version online"),
                        support_.launcher ? L(L"feito pelo launcher", L"done by the launcher") : onOff(settings_.searchVersion), [self](int) {
                            if (self->support_.launcher) return;
                            self->settings_.searchVersion = !self->settings_.searchVersion;
                            self->settingsDirty_ = true;
                        }});
        list.push_back({L(L"Voltar ao jogo", L"Return to game"), L"", nullptr, [self] { self->close(); }});
        list.push_back({L(L"Sair para a área de trabalho", L"Quit to desktop"), L">", nullptr, go(Page::Quit)});
        break;
    case Page::Video: {
        const std::wstring mode = settings_.window == W::Fullscreen ? L(L"tela cheia", L"fullscreen")
                                  : settings_.window == W::Borderless ? L(L"janela sem bordas", L"borderless window")
                                                                       : L(L"janela", L"window");
        list.push_back({L(L"Modo de tela", L"Display mode"), mode, [self](int d) {
                            const int n = (int(self->settings_.window) + d + 3) % 3;
                            self->settings_.window = W(n);
                            self->settingsDirty_ = true;
                        }});
        {
            const bool windowed = settings_.window != W::Fullscreen;
            const int now = native::GameSettings::fitWindowHeight(settings_.windowHeight, support_.windowHeight);
            const std::wstring value = windowed ? std::to_wstring(native::pictureWidth(now, settings_.shape == S::Wide)) + L"x" + std::to_wstring(now)
                                                : L(L"só em janela", L"window only");
            list.push_back({L(L"Tamanho da janela", L"Window size"), value, [self, windowed, now](int d) {
                                if (!windowed) return;
                                const auto& all = native::GameSettings::kWindowHeights;
                                const int i = int(std::find(std::begin(all), std::end(all), now) - std::begin(all)) + d;
                                if (i < 0 || i >= int(std::size(all)) || all[i] > self->support_.windowHeight) return;
                                self->settings_.windowHeight = all[i];
                                self->settingsDirty_ = true;
                            }});
        }
        list.push_back({L(L"Proporção da imagem", L"Aspect ratio"),
                        settings_.shape == S::Wide ? L(L"16:9 (mostra mais dos lados)", L"16:9 (shows more at the sides)")
                        : settings_.shape == S::Fill ? L(L"preencher (estica a imagem)", L"fill (stretches the picture)")
                                                     : L(L"4:3 (original)", L"4:3 (original)"),
                        [self](int d) {
                            self->settings_.shape = S((int(self->settings_.shape) + d + 3) % 3);
                            self->settingsDirty_ = true;
                        }});
        list.push_back({L(L"60 quadros por segundo", L"60 frames per second"),
                        settings_.sixty && support_.sixtyPaused ? L(L"ligado (em pausa: o PC não acompanha)", L"on (paused: this PC cannot keep up)")
                                                                : onOff(settings_.sixty),
                        [self](int) {
                            self->settings_.sixty = !self->settings_.sixty;
                            self->settingsDirty_ = true;
                        }});
        list.push_back({L"VSync", support_.vulkanWindow ? onOff(settings_.vsync) : L(L"só com Vulkan", L"Vulkan only"), [self](int) {
                            if (!self->support_.vulkanWindow) return;
                            self->settings_.vsync = !self->settings_.vsync;
                            self->settingsDirty_ = true;
                        }});
        list.push_back({L(L"Imagem ampliada", L"Picture scaling"), !support_.vulkanWindow ? L(L"só com Vulkan", L"Vulkan only")
                        : settings_.smooth ? L(L"suave", L"smooth") : L(L"pixels nítidos", L"sharp pixels"),
                        [self](int) {
                            if (!self->support_.vulkanWindow) return;
                            self->settings_.smooth = !self->settings_.smooth;
                            self->settingsDirty_ = true;
                        }});
        list.push_back({L(L"Qualidade da imagem", L"Picture quality"), (support_.vulkanRender ? qualityName() : L(L"só com Vulkan", L"Vulkan only")) + L"  >",
                        nullptr, go(Page::Quality)});
        list.push_back({L(L"PC SETTINGS no menu OPTIONS", L"PC SETTINGS in the OPTIONS menu"),
                        support_.vulkanRender ? onOff(settings_.optionsLine) : L(L"só com Vulkan", L"Vulkan only"), [self](int) {
                            if (!self->support_.vulkanRender) return;
                            self->settings_.optionsLine = !self->settings_.optionsLine;
                            self->settingsDirty_ = true;
                        }});
        std::wstring renderer = settings_.vulkan ? L"Vulkan" : L"Software";
        if (rendererChanged()) renderer += L(L"  (vale ao reiniciar)", L"  (applies on restart)");
        list.push_back({L(L"Renderizador", L"Renderer"), renderer, [self](int) {
                            self->settings_.vulkan = !self->settings_.vulkan;
                            self->settingsDirty_ = true;
                        }});
        list.push_back({support_.edition == native::Edition::Remastered ? L(L"Usar os padrões da Remastered", L"Use the Remastered defaults")
                                                                        : L(L"Usar os padrões da Original", L"Use the Original defaults"),
                        L"", nullptr, [self] {
                            self->settings_.usePictureOf(self->support_.edition);
                            self->settingsDirty_ = true;
                        }});
        back(Page::Main);
        break;
    }
    case Page::Quality: {
        const std::wstring only = L(L"só com Vulkan", L"Vulkan only"), none = L(L"a placa não tem", L"not on this card");
        list.push_back({L(L"Qualidade", L"Quality"), support_.vulkanRender ? qualityName() : only, [self](int d) {
                            if (!self->support_.vulkanRender) return;
                            const Q now = self->settings_.quality(); // from a custom one: down to High, up to Original
                            const int next = now == Q::Custom ? (d > 0 ? 0 : int(Q::High)) : (int(now) + d + int(Q::Custom)) % int(Q::Custom);
                            self->settings_.useQuality(Q(next));
                            self->settingsDirty_ = true;
                        }});
        {
            static const wchar_t* const sizes[] = {L"640x480", L"1280x960", L"1920x1440", L"2560x1920"};
            const int sc = std::clamp(settings_.scale, 1, 4);
            std::wstring value = (sc == 1 ? L(L"original", L"original") : std::to_wstring(sc) + L"x") + L" (" + sizes[sc - 1] + L")";
            if (!support_.vulkanRender) value = L(L"só com Vulkan", L"Vulkan only");
            list.push_back({L(L"Resolução interna", L"Internal resolution"), value, [self](int d) {
                                if (!self->support_.vulkanRender) return;
                                self->settings_.scale = std::clamp(self->settings_.scale + d, 1, 4);
                                self->settingsDirty_ = true;
                            }});
        }
        // 1, 2, 4... up to what the card has.
        const auto power = [&](const wchar_t* pt, const wchar_t* en, int native::GameSettings::* field, int most, const std::wstring& first) {
            const int now = std::min(settings_.*field, most);
            list.push_back({L(pt, en), !support_.vulkanRender ? only : most < 2 ? none : now < 2 ? first : std::to_wstring(now) + L"x",
                            [self, field, most, now](int d) {
                                if (!self->support_.vulkanRender || most < 2) return;
                                self->settings_.*field = std::clamp(d > 0 ? now * 2 : now / 2, 1, most);
                                self->settingsDirty_ = true;
                            }});
        };
        power(L"Suavização dos contornos", L"Edge smoothing", &native::GameSettings::smoothing, support_.samples, onOff(false));
        power(L"Nitidez das texturas de lado", L"Texture sharpness at an angle", &native::GameSettings::textureFilter, support_.anisotropy,
              L(L"original", L"original"));
        list.push_back({L(L"Sombra de contato", L"Contact shadow"), support_.vulkanRender ? onOff(settings_.contactShadow) : only, [self](int) {
                            if (!self->support_.vulkanRender) return;
                            self->settings_.contactShadow = !self->settings_.contactShadow;
                            self->settingsDirty_ = true;
                        }});
        back(Page::Video);
        break;
    }
    case Page::Sound:
        list.push_back({L(L"Volume", L"Volume"), std::to_wstring(settings_.volume) + L"%", [self](int d) {
                            self->settings_.volume = std::clamp(self->settings_.volume + 5 * d, 0, 100);
                            self->settingsDirty_ = true;
                        }});
        list.push_back({L(L"Som", L"Sound"), settings_.mute ? L(L"mudo", L"muted") : L(L"ligado", L"on"), [self](int) {
                            self->settings_.mute = !self->settings_.mute;
                            self->settingsDirty_ = true;
                        }});
        back(Page::Main);
        break;
    case Page::Controls: {
        using Layout = native::ButtonLayout;
        const Layout layout = controls_.buttonLayout();
        list.push_back({L(L"Botões do controle", L"Gamepad buttons"),
                        layout == Layout::Standard  ? L(L"padrão", L"standard")
                        : layout == Layout::Swapped ? L(L"A/B e X/Y trocados", L"A/B and X/Y swapped")
                                                    : L(L"personalizado", L"custom"),
                        [self, layout](int) {
                            self->controls_.setButtonLayout(layout == Layout::Standard ? Layout::Swapped : Layout::Standard);
                            self->controlsDirty_ = true;
                        }});
        list.push_back({L(L"Zona morta do analógico", L"Stick dead zone"), std::to_wstring(settings_.deadZone) + L"%", [self](int d) {
                            const int next = d > 0 ? self->settings_.deadZone / 5 * 5 + 5 : (self->settings_.deadZone + 4) / 5 * 5 - 5;
                            self->settings_.deadZone = std::clamp(next, 5, 60);
                            self->settingsDirty_ = true;
                        }});
        for (const auto& row : kActions) {
            const Action a = row.action;
            list.push_back({portuguese_ ? row.pt : row.en, bindingText(a), nullptr, [self, a] { self->capturing_ = true; self->captureAction_ = a; }});
        }
        list.push_back({L(L"Restaurar padrões", L"Restore defaults"), L"", nullptr, [self] {
                            const auto defaults = native::InputMap::defaults();
                            for (size_t i = 0; i < size_t(Action::Count); ++i)
                                self->controls_.bind(Action(i), defaults.bindings(Action(i)));
                            self->controlsDirty_ = true;
                            self->settings_.deadZone = native::GameSettings{}.deadZone;
                            self->settingsDirty_ = true;
                        }});
        back(Page::Main);
        break;
    }
    case Page::Quit:
        list.push_back({L(L"Não, continuar jogando", L"No, keep playing"), L"", nullptr, go(Page::Main)});
        list.push_back({L(L"Sim, sair", L"Yes, quit"), L"", nullptr, [self] { self->quit_ = true; }});
        break;
    }
    return list;
}

void SettingsMenu::press(MenuKey key) {
    if (!open_ || capturing_) return;
    const auto list = items();
    const int n = int(list.size());
    switch (key) {
    case MenuKey::Up: selected_ = (selected_ + n - 1) % n; break;
    case MenuKey::Down: selected_ = (selected_ + 1) % n; break;
    case MenuKey::Left: case MenuKey::Right:
        if (list[size_t(selected_)].change) list[size_t(selected_)].change(key == MenuKey::Left ? -1 : 1);
        break;
    case MenuKey::Confirm:
        if (list[size_t(selected_)].confirm) list[size_t(selected_)].confirm();
        else if (list[size_t(selected_)].change) list[size_t(selected_)].change(1);
        break;
    case MenuKey::Back:
        if (page_ == Page::Main) close();
        else show(page_ == Page::Quality ? Page::Video : Page::Main);
        break;
    }
}

void SettingsMenu::capture(const Binding& input) {
    if (!capturing_ || page_ != Page::Controls) return;
    capturing_ = false;
    // The new input replaces the bindings of the same kind (keyboard or gamepad), keeping the other kind.
    const Action a = captureAction_;
    const bool keyboard = input.kind == Binding::Kind::Key;
    std::vector<Binding> kept;
    for (const auto& b : controls_.bindings(a))
        if ((b.kind == Binding::Kind::Key) != keyboard) kept.push_back(b);
    kept.insert(kept.begin(), input);
    controls_.bind(a, kept);
    controlsDirty_ = true;
}

bool SettingsMenu::takeSettingsChange() { return std::exchange(settingsDirty_, false); }
bool SettingsMenu::takeControlsChange() { return std::exchange(controlsDirty_, false); }

std::wstring SettingsMenu::title() const {
    switch (page_) {
    case Page::Video: return L(L"Vídeo", L"Video");
    case Page::Quality: return L(L"Qualidade da imagem", L"Picture quality");
    case Page::Sound: return L(L"Som", L"Sound");
    case Page::Controls: return L(L"Controles", L"Controls");
    case Page::Quit: return L(L"Sair do jogo?", L"Quit the game?");
    default: return L(L"Configurações", L"Settings");
    }
}

std::vector<SettingsMenu::Row> SettingsMenu::rows() const {
    std::vector<Row> out;
    const auto list = items();
    for (size_t i = 0; i < list.size(); ++i) out.push_back({list[i].label, list[i].value, int(i) == selected_, list[i].header});
    return out;
}

std::wstring SettingsMenu::hint() const {
    if (capturing_) return L(L"Pressione a tecla ou o botão novo (Esc cancela)", L"Press the new key or button (Esc cancels)");
    if (page_ == Page::Main && items()[size_t(selected_)].label == L(L"Idioma do jogo", L"Game language")) {
        const auto* pack = support_.languageRefused ? nullptr : languagePack();
        const bool other = (pack ? pack->language : native::Language::English) != support_.playedLanguage;
        std::wstring text;
        if (pack && !pack->reviewed) text = L(L"Tradução não revisada por falante nativo.", L"Translation not reviewed by a native speaker.");
        if (other) text += (text.empty() ? L"" : L"\n") + std::wstring(L(L"O idioma novo vale quando o jogo abrir de novo.", L"The new language is for the next time the game opens."));
        if (!text.empty()) return text;
    }
    if (page_ == Page::Quit) return L(L"O que não foi salvo no jogo será perdido.", L"Anything not saved in the game will be lost.");
    if (page_ == Page::Quality) return L(L"Mais qualidade pede mais da placa de vídeo.", L"More quality asks more of the graphics card.");
    if (page_ == Page::Controls) return L(L"Setas: escolher e mudar   Enter: trocar   Esc: voltar", L"Arrows: choose and change   Enter: rebind   Esc: back");
    return L(L"Setas: escolher e mudar   Enter: confirmar   Esc: voltar", L"Arrows: choose and change   Enter: confirm   Esc: back");
}

void drawMenu(const SettingsMenu& menu, std::vector<uint32_t>& rgba, int width, int height) {
    if (width <= 0 || height <= 0) return;
    if (rgba.size() != size_t(width) * height) rgba.assign(size_t(width) * height, 0xff000000u);
    // Dim the picture, then draw with GDI into a 32-bit DIB (BGRA) and convert back.
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bitmap) { DeleteDC(dc); return; }
    auto* px = static_cast<uint32_t*>(bits);
    for (size_t i = 0; i < rgba.size(); ++i) {
        const uint32_t p = rgba[i];
        const uint32_t r = (p & 0xff) / 3, g = ((p >> 8) & 0xff) / 3, b = ((p >> 16) & 0xff) / 3;
        px[i] = r << 16 | g << 8 | b;
    }
    HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
    const int lineH = std::max(12, height / 24);
    HFONT titleFont = CreateFontW(lineH * 3 / 2, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    HFONT bodyFont = CreateFontW(lineH, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
    SetBkMode(dc, TRANSPARENT);
    const int left = width / 10, right = width - width / 10;
    int y = height / 10;
    SelectObject(dc, titleFont);
    SetTextColor(dc, RGB(230, 40, 40));
    const std::wstring title = menu.title();
    TextOutW(dc, left, y, title.c_str(), int(title.size()));
    y += lineH * 2;
    SelectObject(dc, bodyFont);
    const auto rows = menu.rows();
    const int visible = std::max(1, (height - y - lineH * 3) / (lineH + lineH / 4));
    int first = 0;
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i].selected) first = std::max(0, int(i) - visible + 1);
    for (int i = first; i < int(rows.size()) && i < first + visible; ++i) {
        const auto& row = rows[size_t(i)];
        if (row.selected) {
            RECT band{left - 8, y - 2, right + 8, y + lineH + 2};
            HBRUSH brush = CreateSolidBrush(RGB(90, 20, 20));
            FillRect(dc, &band, brush);
            DeleteObject(brush);
        }
        SetTextColor(dc, row.selected ? RGB(255, 255, 255) : RGB(200, 200, 200));
        TextOutW(dc, left, y, row.label.c_str(), int(row.label.size()));
        std::wstring value = row.value;
        if (menu.capturing() && row.selected) value = L"...";
        SIZE size{};
        GetTextExtentPoint32W(dc, value.c_str(), int(value.size()), &size);
        TextOutW(dc, right - size.cx, y, value.c_str(), int(value.size()));
        y += lineH + lineH / 4;
    }
    SetTextColor(dc, RGB(160, 160, 160));
    const std::wstring hint = menu.hint();
    const size_t cut = hint.find(L'\n');
    if (cut != std::wstring::npos) TextOutW(dc, left, height - lineH * 3, hint.c_str(), int(cut));
    const std::wstring last = cut == std::wstring::npos ? hint : hint.substr(cut + 1);
    TextOutW(dc, left, height - lineH * 2, last.c_str(), int(last.size()));
    GdiFlush();
    for (size_t i = 0; i < rgba.size(); ++i) {
        const uint32_t p = px[i];
        rgba[i] = 0xff000000u | (p & 0xff) << 16 | (p & 0xff00) | ((p >> 16) & 0xff);
    }
    SelectObject(dc, oldBitmap);
    DeleteObject(titleFont);
    DeleteObject(bodyFont);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

} // namespace ib::app

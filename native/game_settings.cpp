// SPDX-License-Identifier: MIT
#include "ib/game_settings.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <map>
#include <sstream>

#ifdef _WIN32
#include <shlobj.h>
#include <windows.h>
#endif

namespace ib::native {
namespace {

std::string trim(std::string s) {
    const auto keep = [](unsigned char c) { return !std::isspace(c); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), keep));
    s.erase(std::find_if(s.rbegin(), s.rend(), keep).base(), s.end());
    return s;
}

// "section/key" -> raw value (strings without their quotes).
std::map<std::string, std::string> readToml(const std::string& text) {
    std::map<std::string, std::string> values;
    std::istringstream in(text);
    std::string line, section;
    while (std::getline(in, line)) {
        bool quoted = false;
        for (size_t i = 0; i < line.size(); ++i) { // comments outside strings
            if (line[i] == '"') quoted = !quoted;
            else if (line[i] == '#' && !quoted) { line.resize(i); break; }
        }
        line = trim(line);
        if (line.empty()) continue;
        if (line.front() == '[' && line.back() == ']') { section = trim(line.substr(1, line.size() - 2)); continue; }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
        values[section.empty() ? key : section + "/" + key] = value;
    }
    return values;
}

bool readBool(const std::string& v, bool& out) {
    if (v == "true") { out = true; return true; }
    if (v == "false") { out = false; return true; }
    return false;
}

std::string windowSizeText(int height) { return std::to_string(height * 4 / 3) + "x" + std::to_string(height); }

} // namespace

Installation Installation::parse(const std::string& text, std::string* problem) {
    Installation out;
    const auto values = readToml(text);
    if (auto it = values.find("saves"); it != values.end()) {
        if (it->second == "documentos") out.documents = true;
        else if (it->second != "instalacao" && problem) *problem += "saves: " + it->second + "\n";
    }
    if (auto it = values.find("edicao"); it != values.end()) {
        if (it->second == "remastered") out.edition = Edition::Remastered;
        else if (it->second != "original" && problem) *problem += "edicao: " + it->second + "\n";
    }
    return out;
}

Installation Installation::load(const std::filesystem::path& gameDir, std::string* problem) {
    std::ifstream in(gameDir / "instalacao.toml", std::ios::binary);
    if (!in) return {};
    return parse(std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>()), problem);
}

std::string Installation::text() const {
    std::ostringstream out;
    out << "# Illbleed: escolhas da instalacao (para mudar, instale de novo por cima)\n"
        << "# onde ficam os saves: \"instalacao\" = pasta save do jogo;\n"
        << "# \"documentos\" = Documentos\\DC-Recomp\\Illbleed\\saves\n"
        << "saves = \"" << (documents ? "documentos" : "instalacao") << "\"\n"
        << "# original ou remastered: so muda os padroes das configuracoes\n"
        << "edicao = \"" << (edition == Edition::Remastered ? "remastered" : "original") << "\"\n";
    return out.str();
}

GameSettings GameSettings::defaults(Edition edition) {
    GameSettings s;
    if (edition == Edition::Remastered) {
        s.useQuality(Quality::Medium);
        s.windowHeight = 960;
        s.optionsLine = true;
        s.shape = Shape::Wide;
        s.sixty = true;
    }
    return s;
}

void GameSettings::usePictureOf(Edition edition) {
    GameSettings s = defaults(edition);
    s.window = window;
    s.vulkan = vulkan;
    s.mute = mute;
    s.volume = volume;
    s.deadZone = deadZone;
    s.searchVersion = searchVersion;
    *this = s;
}

namespace {
struct QualityValues { int scale, smoothing, textureFilter; bool contactShadow; bool operator==(const QualityValues&) const = default; };
constexpr QualityValues kQualities[] = {{1, 1, 1, false}, {2, 1, 4, false}, {2, 4, 16, false}, {3, 4, 16, true}};
}

GameSettings::Quality GameSettings::quality() const {
    const auto at = std::find(std::begin(kQualities), std::end(kQualities), QualityValues{scale, smoothing, textureFilter, contactShadow});
    return Quality(at - std::begin(kQualities)); // Custom is the one after the last
}

void GameSettings::useQuality(Quality quality) {
    if (quality == Quality::Custom) return;
    const auto& q = kQualities[size_t(quality)];
    scale = q.scale;
    smoothing = q.smoothing;
    textureFilter = q.textureFilter;
    contactShadow = q.contactShadow;
}

int GameSettings::fitWindowHeight(int wanted, int available) {
    int best = kWindowHeights[0];
    for (int h : kWindowHeights)
        if (h <= wanted && h <= available) best = h;
    return best;
}

bool GameSettings::parse(const std::string& text, std::string* problems) {
    const auto values = readToml(text);
    std::string bad;
    auto get = [&](const char* key) -> const std::string* {
        auto it = values.find(key);
        return it == values.end() ? nullptr : &it->second;
    };
    if (auto v = get("tela/modo")) {
        if (*v == "janela") window = Window::Windowed;
        else if (*v == "tela_cheia") window = Window::Fullscreen;
        else if (*v == "sem_bordas") window = Window::Borderless;
        else bad += "tela/modo: " + *v + "\n";
    }
    auto flag = [&](const char* key, bool& field) {
        if (auto v = get(key); v && !readBool(*v, field)) bad += std::string(key) + ": " + *v + "\n";
    };
    flag("tela/vsync", vsync);
    flag("tela/suave", smooth);
    flag("tela/linha_opcoes", optionsLine);
    flag("tela/quadros_60", sixty);
    if (auto v = get("tela/proporcao")) {
        if (*v == "4:3") shape = Shape::Original;
        else if (*v == "16:9") shape = Shape::Wide;
        else if (*v == "preencher") shape = Shape::Fill;
        else bad += "tela/proporcao: " + *v + "\n";
    }
    if (auto v = get("tela/tamanho")) {
        bool found = false;
        for (int h : kWindowHeights)
            if (*v == windowSizeText(h)) { windowHeight = h; found = true; }
        if (!found) bad += "tela/tamanho: " + *v + "\n";
    }
    if (auto v = get("render/backend")) {
        if (*v == "vulkan") vulkan = true;
        else if (*v == "software") vulkan = false;
        else bad += "render/backend: " + *v + "\n";
    }
    if (auto v = get("render/escala")) {
        try {
            scale = std::clamp(std::stoi(*v), 1, 4);
        } catch (...) {
            bad += "render/escala: " + *v + "\n";
        }
    }
    const auto power = [&](const char* key, int most, int& field) { // 1, 2, 4... up to `most`
        const auto v = get(key);
        if (!v) return;
        for (int n = 1; n <= most; n *= 2)
            if (*v == std::to_string(n)) { field = n; return; }
        bad += std::string(key) + ": " + *v + "\n";
    };
    power("render/suavizacao", 8, smoothing);
    power("render/filtro_texturas", 16, textureFilter);
    flag("render/sombra_contato", contactShadow);
    if (auto v = get("audio/volume")) {
        try {
            volume = std::clamp(std::stoi(*v), 0, 100);
        } catch (...) {
            bad += "audio/volume: " + *v + "\n";
        }
    }
    flag("audio/mudo", mute);
    if (auto v = get("controles/zona_morta")) {
        try {
            deadZone = std::clamp(std::stoi(*v), 5, 60);
        } catch (...) {
            bad += "controles/zona_morta: " + *v + "\n";
        }
    }
    flag("versao/procurar", searchVersion);
    if (problems) *problems = bad;
    return bad.empty();
}

std::string GameSettings::text() const {
    std::ostringstream out;
    out << "# Illbleed: configuracoes (menu do jogo, tecla F1, ou pagina do RecompLauncher)\n\n"
        << "[tela]\n"
        << "# janela, tela_cheia ou sem_bordas\n"
        << "modo = \"" << (window == Window::Fullscreen ? "tela_cheia" : window == Window::Borderless ? "sem_bordas" : "janela") << "\"\n"
        << "# esperar o monitor (sem rasgos, um pouco mais de atraso)\n"
        << "vsync = " << (vsync ? "true" : "false") << "\n"
        << "# imagem suavizada ao ampliar (false = pixels nitidos)\n"
        << "suave = " << (smooth ? "true" : "false") << "\n"
        << "# 4:3 (original), 16:9 (mostra mais do cenario dos lados) ou preencher (estica a imagem ate as bordas)\n"
        << "proporcao = \"" << (shape == Shape::Fill ? "preencher" : shape == Shape::Wide ? "16:9" : "4:3") << "\"\n"
        << "# linha PC SETTINGS na tela OPTIONS do jogo (so com Vulkan)\n"
        << "linha_opcoes = " << (optionsLine ? "true" : "false") << "\n"
        << "# 60 quadros por segundo tambem onde o jogo desenha 30; a velocidade do jogo nao muda\n"
        << "quadros_60 = " << (sixty ? "true" : "false") << "\n"
        << "# tamanho da janela: 640x480, 960x720, 1280x960, 1600x1200 ou 1920x1440 (em 16:9, a mesma altura e mais larga)\n"
        << "tamanho = \"" << windowSizeText(windowHeight) << "\"\n\n"
        << "[render]\n"
        << "# vulkan (placa de video) ou software\n"
        << "backend = \"" << (vulkan ? "vulkan" : "software") << "\"\n"
        << "# resolucao interna (so com Vulkan): 1 = 640x480, 2 = 1280x960, 3 = 1920x1440, 4 = 2560x1920\n"
        << "escala = " << scale << "\n"
        << "# suavizacao dos contornos (so com Vulkan): 1 = desligada, 2, 4 ou 8 amostras por pixel\n"
        << "suavizacao = " << smoothing << "\n"
        << "# nitidez das texturas vistas de lado (so com Vulkan): 1 = original, 2, 4, 8 ou 16\n"
        << "filtro_texturas = " << textureFilter << "\n"
        << "# sombra suave onde os objetos encostam no chao e nas paredes (so com Vulkan)\n"
        << "sombra_contato = " << (contactShadow ? "true" : "false") << "\n\n"
        << "[audio]\n"
        << "# 0 a 100\n"
        << "volume = " << volume << "\n"
        << "mudo = " << (mute ? "true" : "false") << "\n\n"
        << "[controles]\n"
        << "# zona morta do analogico, em % (5 a 60): aumente se o personagem anda sozinho\n"
        << "zona_morta = " << deadZone << "\n\n"
        << "[versao]\n"
        << "# ao abrir, ver no GitHub se ha versao nova e avisar no menu principal (nunca dentro do RecompLauncher)\n"
        << "procurar = " << (searchVersion ? "true" : "false") << "\n";
    return out.str();
}

std::string GameSettings::load(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::string problems;
    parse(text, &problems);
    return problems;
}

bool GameSettings::save(const std::filesystem::path& file) const {
    const auto temp = std::filesystem::path(file).concat(L".tmp");
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << text();
        if (!out) return false;
    }
    std::error_code ec;
    std::filesystem::rename(temp, file, ec);
    return !ec;
}

std::filesystem::path savesFolder(const std::filesystem::path& gameDir) {
    if (Installation::load(gameDir).documents) {
#ifdef _WIN32
        PWSTR documents = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents))) {
            std::filesystem::path p = std::filesystem::path(documents) / "DC-Recomp" / "Illbleed" / "saves";
            CoTaskMemFree(documents);
            return p;
        }
#endif
    }
    return gameDir / "save";
}

} // namespace ib::native

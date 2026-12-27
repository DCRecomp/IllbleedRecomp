#include "ib/texture_packs.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <memory>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#endif
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS (1 << 14)
#include "stb_image.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace ib::native::render {
namespace {

namespace fs = std::filesystem;

std::string u8(const fs::path& path) {
    const auto value = path.u8string();
    return std::string(value.begin(), value.end());
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return value;
}

fs::path resolveCase(const fs::path& path) {
    std::error_code ec;
    if (fs::exists(path, ec)) return path;
    const fs::path parent = path.parent_path();
    const std::string wanted = lower(u8(path.filename()));
    for (const auto& entry : fs::directory_iterator(parent, ec)) {
        if (lower(u8(entry.path().filename())) == wanted) return entry.path();
    }
    return path;
}

bool readFile(const fs::path& path, uint64_t limit, std::string& out, std::string& why) {
    std::error_code ec;
    const uint64_t size = fs::file_size(path, ec);
    if (ec) { why = "ilegivel (" + ec.message() + ")"; return false; }
    if (size > limit) { why = "PNG acima do limite de " + std::to_string(limit) + " bytes"; return false; }
    std::ifstream in(path, std::ios::binary);
    out.resize(size_t(size));
    if (!in || !in.read(out.data(), std::streamsize(size))) { why = "ilegivel"; return false; }
    return true;
}

} // namespace

TexturePacks TexturePacks::discover(const fs::path& modsDir, std::vector<std::string>* problems) {
    std::vector<Package> packages;
    std::error_code ec;
    if (!fs::is_directory(modsDir, ec)) return from_dirs(packages, problems);
    for (const auto& entry : fs::directory_iterator(modsDir, ec)) {
        if (!entry.is_directory(ec)) continue;
        const fs::path textures = resolveCase(entry.path() / "texturas");
        if (!fs::is_directory(textures, ec)) continue;
        packages.push_back({u8(entry.path().filename()), entry.path(), 0});
    }
    std::sort(packages.begin(), packages.end(), [](const Package& a, const Package& b) {
        return lower(a.id) < lower(b.id);
    });
    return from_dirs(packages, problems);
}

TexturePacks TexturePacks::from_dirs(const std::vector<Package>& packages, std::vector<std::string>* problems) {
    TexturePacks out;
    out.packages_ = packages;
    for (uint32_t pi = 0; pi < out.packages_.size(); ++pi) {
        Package& package = out.packages_[pi];
        const fs::path dir = resolveCase(package.dir / "texturas");
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) continue;
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(dir, ec))
            if (entry.is_regular_file(ec)) files.push_back(entry.path());
        std::sort(files.begin(), files.end());
        uint64_t bad = 0;
        std::string firstBad;
        for (const fs::path& file : files) {
            if (lower(u8(file.extension())) != ".png") continue;
            const auto id = parse_texture_id(u8(file.stem()));
            if (!id) {
                if (!bad++) firstBad = u8(file.filename());
                continue;
            }
            auto [it, fresh] = out.index_.try_emplace(*id);
            if (!fresh) { ++out.stats_.overridden; continue; }
            it->second.file = file;
            it->second.package = pi;
            out.sizes_.insert(size(id->width, id->height));
            ++package.textures;
        }
        out.stats_.bad_names += bad;
        if (bad && problems)
            problems->push_back("pacote " + package.id + ": " + std::to_string(bad) +
                                " PNG com nome invalido (" + firstBad + "): ignorados");
    }
    out.stats_.indexed = out.index_.size();
    return out;
}

std::optional<ReplacementTexture> TexturePacks::load(const TextureId& id, std::string& why) const {
    const auto it = index_.find(id);
    if (it == index_.end()) return std::nullopt;
    const std::string from = " (" + packages_[it->second.package].id + ")";
    std::string file;
    if (!readFile(it->second.file, limits_.max_file, file, why)) {
        why += from;
        return std::nullopt;
    }
    int w = 0, h = 0, components = 0;
    const auto* data = reinterpret_cast<const stbi_uc*>(file.data());
    if (file.size() > size_t(INT32_MAX) || !stbi_info_from_memory(data, int(file.size()), &w, &h, &components)) {
        why = "PNG ilegivel" + from;
        return std::nullopt;
    }
    const uint32_t uw = uint32_t(w), uh = uint32_t(h);
    if (uw > limits_.max_side || uh > limits_.max_side) {
        why = std::to_string(uw) + "x" + std::to_string(uh) + " acima do limite" + from;
        return std::nullopt;
    }
    if (uw % id.width || uh % id.height || uw / id.width != uh / id.height ||
        uw / id.width < 1 || uw / id.width > 16) {
        why = "dimensoes incompatíveis com a textura original" + from;
        return std::nullopt;
    }
    std::unique_ptr<stbi_uc, void (*)(void*)> pixels(
        stbi_load_from_memory(data, int(file.size()), &w, &h, &components, 4), stbi_image_free);
    if (!pixels || uint32_t(w) != uw || uint32_t(h) != uh) {
        why = "PNG ilegivel ou dimensoes diferentes" + from;
        return std::nullopt;
    }
    ReplacementTexture out{uw, uh, std::vector<uint32_t>(size_t(uw) * uh)};
    const stbi_uc* source = pixels.get();
    for (uint32_t& texel : out.argb) {
        texel = (uint32_t(source[3]) << 24) | (uint32_t(source[0]) << 16) |
                (uint32_t(source[1]) << 8) | source[2];
        source += 4;
    }
    return out;
}

} // namespace ib::native::render

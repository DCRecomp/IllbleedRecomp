#pragma once

#include "ib/texture_replacement.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ib::native::render {

// Player-owned texture packs: <mods>/<package>/texturas/<w>x<h>-<16hex>.png.
// No game art is stored in the repository. Packages are evaluated in the order
// given to from_dirs; the first package with a texture wins.
class TexturePacks final : public ITextureReplacements {
public:
    struct Package {
        std::string id;
        std::filesystem::path dir;
        uint32_t textures = 0;
    };
    struct Limits {
        uint64_t max_file = 64ull << 20;
        uint32_t max_side = 8192;
    };
    struct Stats {
        uint64_t indexed = 0, overridden = 0, bad_names = 0;
    };

    static TexturePacks discover(const std::filesystem::path& modsDir,
                                 std::vector<std::string>* problems = nullptr);
    static TexturePacks from_dirs(const std::vector<Package>& packages,
                                  std::vector<std::string>* problems = nullptr);

    bool empty() const override { return index_.empty(); }
    bool hasSize(uint32_t width, uint32_t height) const override { return sizes_.contains(size(width, height)); }
    bool has(const TextureId& id) const override { return index_.contains(id); }
    std::optional<ReplacementTexture> load(const TextureId& id, std::string& why) const override;

    const std::vector<Package>& packages() const { return packages_; }
    const Stats& stats() const { return stats_; }
    Limits& limits() { return limits_; }

private:
    struct Entry {
        std::filesystem::path file;
        uint32_t package = 0;
    };
    struct Hash {
        size_t operator()(const TextureId& id) const {
            return size_t(id.content ^ (uint64_t(id.width) << 40) ^ id.height);
        }
    };
    static uint64_t size(uint32_t width, uint32_t height) { return (uint64_t(width) << 32) | height; }

    std::vector<Package> packages_;
    std::unordered_map<TextureId, Entry, Hash> index_;
    std::unordered_set<uint64_t> sizes_;
    Limits limits_;
    Stats stats_;
};

} // namespace ib::native::render

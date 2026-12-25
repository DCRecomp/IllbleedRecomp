#pragma once

#include "ib/texture_replacement.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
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
        uint32_t per_frame = 8;
        uint64_t bytes_per_frame = 64ull << 20;
        uint64_t max_file = 64ull << 20;
        uint32_t max_side = 8192;
        uint64_t max_resident = 1024ull << 20;
    };
    struct Stats {
        uint64_t indexed = 0, overridden = 0, bad_names = 0;
        uint64_t loaded = 0, rejected = 0, deferred = 0;
        uint64_t bytes = 0;
        uint32_t max_factor = 0;
    };

    static TexturePacks discover(const std::filesystem::path& modsDir,
                                 std::vector<std::string>* problems = nullptr);
    static TexturePacks from_dirs(const std::vector<Package>& packages,
                                  std::vector<std::string>* problems = nullptr);

    const ReplacementTexture* find(const TextureId& id) override;
    void begin_frame() override { frameCount_ = 0; frameBytes_ = 0; }
    bool deferred(const TextureId& id) const override;

    bool empty() const { return index_.empty(); }
    const std::vector<Package>& packages() const { return packages_; }
    const Stats& stats() const { return stats_; }
    Limits& limits() { return limits_; }
    const std::vector<std::string>& rejections() const { return rejections_; }

private:
    struct Entry {
        std::filesystem::path file;
        uint32_t package = 0;
        enum class State : uint8_t { Indexed, Loaded, Rejected, Deferred } state = State::Indexed;
        ReplacementTexture texture;
    };
    struct Hash {
        size_t operator()(const TextureId& id) const {
            return size_t(id.content ^ (uint64_t(id.width) << 40) ^ id.height);
        }
    };
    void reject(const TextureId& id, Entry& entry, const std::string& why);

    std::vector<Package> packages_;
    std::unordered_map<TextureId, Entry, Hash> index_;
    std::vector<std::string> rejections_;
    Limits limits_;
    Stats stats_;
    uint32_t frameCount_ = 0;
    uint64_t frameBytes_ = 0;
};

} // namespace ib::native::render

#include "ib/texture_replacement.hpp"

#include <algorithm>
#include <cstdio>
#include <memory>

namespace ib::native::render {
namespace {

uint64_t mix64(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    h *= 0xff51afd7ed558ccdull;
    return h ^ (h >> 33);
}

} // namespace

std::string TextureId::text() const {
    char buffer[48];
    std::snprintf(buffer, sizeof buffer, "%ux%u-%016llx", width, height,
                  static_cast<unsigned long long>(content));
    return buffer;
}

TextureId texture_id(uint32_t width, uint32_t height, std::span<const uint32_t> argb) {
    uint64_t h = 0xCBF29CE484222325ull;
    auto mix = [&](uint32_t value) {
        for (int i = 0; i < 4; ++i) h = (h ^ ((value >> (8 * i)) & 0xff)) * 0x100000001B3ull;
    };
    mix(width);
    mix(height);
    for (uint32_t texel : argb) mix(texel);
    return {width, height, h};
}

std::optional<TextureId> parse_texture_id(const std::string& text) {
    unsigned w = 0, h = 0;
    unsigned long long content = 0;
    int consumed = 0;
    if (std::sscanf(text.c_str(), "%ux%u-%16llx%n", &w, &h, &content, &consumed) != 3 ||
        size_t(consumed) != text.size() || !w || !h)
        return std::nullopt;
    const TextureId id{w, h, content};
    if (id.text() != text) return std::nullopt;
    return id;
}

bool replacement_compatible(const TextureId& id, const ReplacementTexture& replacement) {
    if (!id.width || !id.height || replacement.width % id.width || replacement.height % id.height) return false;
    const uint32_t factor = replacement.width / id.width;
    return factor >= 1 && factor <= 16 && replacement.height / id.height == factor &&
           replacement.argb.size() == size_t(replacement.width) * replacement.height;
}

std::vector<std::vector<uint32_t>> make_mip_levels(uint32_t width, uint32_t height,
                                                    const std::vector<uint32_t>& argb) {
    if (!width || !height || argb.size() != size_t(width) * height) return {};
    std::vector<std::vector<uint32_t>> levels;
    levels.push_back(argb);
    uint32_t sw = width, sh = height;
    size_t sourceIndex = 0;
    while (sw > 1 || sh > 1) {
        const uint32_t dw = std::max(1u, sw / 2), dh = std::max(1u, sh / 2);
        const auto& source = levels[sourceIndex];
        std::vector<uint32_t> next(size_t(dw) * dh);
        for (uint32_t y = 0; y < dh; ++y) {
            uint32_t y0 = y * sh / dh, y1 = (y + 1) * sh / dh;
            if (y1 <= y0) y1 = y0 + 1;
            y1 = std::min(sh, y1);
            for (uint32_t x = 0; x < dw; ++x) {
                uint32_t x0 = x * sw / dw, x1 = (x + 1) * sw / dw;
                if (x1 <= x0) x1 = x0 + 1;
                x1 = std::min(sw, x1);
                uint64_t sums[4] = {};
                unsigned count = 0;
                for (uint32_t sy = y0; sy < y1; ++sy) {
                    for (uint32_t sx = x0; sx < x1; ++sx) {
                        const uint32_t value = source[size_t(sy) * sw + sx];
                        sums[0] += (value >> 16) & 255;
                        sums[1] += (value >> 8) & 255;
                        sums[2] += value & 255;
                        sums[3] += (value >> 24) & 255;
                        ++count;
                    }
                }
                if (!count) continue;
                const auto average = [&](unsigned channel) {
                    return uint32_t((sums[channel] + count / 2) / count);
                };
                next[size_t(y) * dw + x] = (average(3) << 24) | (average(0) << 16) |
                                           (average(1) << 8) | average(2);
            }
        }
        levels.push_back(std::move(next));
        ++sourceIndex;
        sw = dw;
        sh = dh;
    }
    return levels;
}

void apply_texture_replacements(RenderList& list, ITextureReplacements& replacements) {
    replacements.begin_frame();
    for (auto& current : list.textures) {
        if (!current || current->levels.empty()) continue;
        const Texture& original = *current;
        const TextureId id = texture_id(original.width, original.height, original.levels.front());
        const ReplacementTexture* replacement = replacements.find(id);
        if (!replacement || !replacement_compatible(id, *replacement)) continue;
        auto texture = std::make_shared<Texture>();
        texture->width = replacement->width;
        texture->height = replacement->height;
        texture->levels = make_mip_levels(replacement->width, replacement->height, replacement->argb);
        if (texture->levels.empty()) continue;
        const TextureId replacementId = texture_id(replacement->width, replacement->height, replacement->argb);
        texture->key = mix64(original.key ^ 0x9e3779b97f4a7c15ull, id.content) ^
                       mix64(replacementId.content, (uint64_t(replacement->width) << 32) | replacement->height);
        current = std::move(texture);
    }
}

} // namespace ib::native::render

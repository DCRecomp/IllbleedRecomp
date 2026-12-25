#pragma once

#include "ib/render_list.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ib::native::render {

// Identity of decoded content: dimensions and ARGB8888 texels of level 0,
// never the VRAM address or the storage format.
struct TextureId {
    uint32_t width = 0, height = 0;
    uint64_t content = 0;
    bool operator==(const TextureId&) const = default;
    std::string text() const;
};

TextureId texture_id(uint32_t width, uint32_t height, std::span<const uint32_t> argb);
std::optional<TextureId> parse_texture_id(const std::string& text);

struct ReplacementTexture {
    uint32_t width = 0, height = 0;
    std::vector<uint32_t> argb;
};

bool replacement_compatible(const TextureId& id, const ReplacementTexture& replacement);

class ITextureReplacements {
public:
    virtual ~ITextureReplacements() = default;
    virtual const ReplacementTexture* find(const TextureId& id) = 0;
    virtual void begin_frame() {}
    virtual bool deferred(const TextureId&) const { return false; }
};

std::vector<std::vector<uint32_t>> make_mip_levels(uint32_t width, uint32_t height,
                                                    const std::vector<uint32_t>& argb);

// Replaces only textures for which the provider has a compatible replacement.
// The original list is unchanged when there is no provider match.
void apply_texture_replacements(RenderList& list, ITextureReplacements& replacements);

} // namespace ib::native::render

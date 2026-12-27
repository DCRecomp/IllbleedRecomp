#pragma once

#include "ib/render_list.hpp"

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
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

// Where the replacements come from. It does not change after it is made: another thread reads it.
class ITextureReplacements {
public:
    virtual ~ITextureReplacements() = default;
    virtual bool empty() const { return false; }
    // Whether some texture of this size has a replacement: the others need no identity.
    virtual bool hasSize(uint32_t width, uint32_t height) const = 0;
    virtual bool has(const TextureId& id) const = 0;
    // Reads and decodes the picture; nothing and the reason when it cannot be used.
    virtual std::optional<ReplacementTexture> load(const TextureId& id, std::string& why) const = 0;
};

std::vector<std::vector<uint32_t>> make_mip_levels(uint32_t width, uint32_t height,
                                                    const std::vector<uint32_t>& argb);

// Puts the replacements in the pictures. Each texture of the game is identified once, by its content (Texture::key),
// and each replacement is decoded and gets its mipmaps once; both are done on another thread, and the picture
// shows the original until the replacement is ready. New content at the same address of the video memory has another
// key, so it is identified again. Without a replacement the list does not change.
class TextureReplacer {
public:
    struct Limits {
        uint64_t bytes = 1024ull << 20;         // texels kept, with the mipmaps
        uint64_t bytesPerPicture = 64ull << 20; // first shown in one picture, besides the first of them
        size_t known = 8192;                    // identities kept
        bool background = true;                 // false: everything is ready in the same picture (tests)
    };
    struct Stats {
        uint64_t identified = 0;     // identities calculated
        uint64_t loaded = 0;         // replacements decoded, with their mipmaps
        uint64_t rejected = 0;       // that could not be used
        uint64_t dropped = 0;        // released to stay in the limit
        uint64_t bytes = 0;          // kept now
        uint64_t mostBytes = 0;      // kept at most
    };

    explicit TextureReplacer(const ITextureReplacements& source) : TextureReplacer(source, Limits{}) {}
    TextureReplacer(const ITextureReplacements& source, const Limits& limits);
    ~TextureReplacer();
    TextureReplacer(const TextureReplacer&) = delete;
    TextureReplacer& operator=(const TextureReplacer&) = delete;

    bool active() const { return active_; }
    // True when some texture was replaced. For one thread at a time.
    bool apply(RenderList& list);
    // The card could not draw the last picture with its replacements: releases them and keeps half from now on.
    void reduce();
    void wait(); // until nothing is being prepared
    Stats stats() const;
    std::vector<std::string> rejections() const; // "<id>: <reason>"

private:
    struct Known { // a texture of the game
        TextureId id;
        enum class State : uint8_t { Waiting, Original, Replaced } state = State::Waiting;
        uint64_t lastUse = 0;
    };
    struct Entry { // a replacement
        enum class State : uint8_t { None, Loading, Ready, Rejected } state = State::None;
        std::shared_ptr<const Texture> texture;
        uint64_t bytes = 0; // also known after it was released
        uint64_t lastUse = 0, lastShown = 0;
    };
    struct Job { std::shared_ptr<const Texture> original; TextureId id; }; // without the original: the id is known
    struct Hash {
        size_t operator()(const TextureId& id) const {
            return size_t(id.content ^ (uint64_t(id.width) << 40) ^ id.height);
        }
    };
    using Lock = std::unique_lock<std::mutex>;

    bool request(Job job, Lock& lock);
    void run(const Job& job, Lock& lock);
    void work();
    bool fits(uint64_t bytes) const;

    const ITextureReplacements& source_;
    const bool active_;
    Limits limits_;
    mutable std::mutex mutex_; // of everything below
    std::condition_variable wake_, idle_;
    std::unordered_map<uint64_t, Known> known_; // by Texture::key
    std::unordered_map<TextureId, Entry, Hash> entries_;
    std::deque<Job> jobs_;
    std::vector<std::string> rejections_;
    Stats stats_;
    uint64_t picture_ = 0, generation_ = 0;
    bool busy_ = false, stop_ = false;
    std::thread worker_; // starts with the first job
};

} // namespace ib::native::render

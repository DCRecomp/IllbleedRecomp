#include "ib/texture_replacement.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <memory>

namespace ib::native::render {
namespace {

constexpr size_t kMostJobs = 256;           // textures waiting for the other thread
constexpr uint64_t kUploadedPictures = 300; // the Vulkan renderer keeps a texture for longer than this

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

TextureReplacer::TextureReplacer(const ITextureReplacements& source, const Limits& limits)
    : source_(source), active_(!source.empty()), limits_(limits) {}

TextureReplacer::~TextureReplacer() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
}

// Whether a replacement fits beside those of the last picture.
bool TextureReplacer::fits(uint64_t bytes) const {
    uint64_t used = 0;
    for (const auto& [id, e] : entries_)
        if (e.texture && e.lastUse + 1 >= picture_) used += e.bytes;
    return used + bytes <= limits_.bytes;
}

bool TextureReplacer::request(Job job, Lock& lock) {
    if (!limits_.background) {
        run(job, lock);
        return true;
    }
    if (jobs_.size() >= kMostJobs) return false; // asked again in the next picture
    if (!worker_.joinable()) worker_ = std::thread([this] { work(); });
    jobs_.push_back(std::move(job));
    wake_.notify_one();
    return true;
}

void TextureReplacer::work() {
    Lock lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return stop_ || !jobs_.empty(); });
        if (stop_) return;
        const Job job = std::move(jobs_.front());
        jobs_.pop_front();
        busy_ = true;
        run(job, lock);
        busy_ = false;
        if (jobs_.empty()) idle_.notify_all();
    }
}

// Identifies a texture and prepares its replacement. The lock is free during the long parts.
void TextureReplacer::run(const Job& job, Lock& lock) {
    TextureId id = job.id;
    if (job.original) {
        const Texture& t = *job.original;
        lock.unlock();
        id = texture_id(t.width, t.height, t.levels.front());
        const bool replaced = source_.has(id);
        lock.lock();
        ++stats_.identified;
        Known& known = known_[t.key];
        known.id = id;
        known.state = replaced ? Known::State::Replaced : Known::State::Original;
        if (!replaced) return;
        Entry& entry = entries_[id];
        if (entry.state != Entry::State::None || (entry.bytes && !fits(entry.bytes))) return;
        entry.state = Entry::State::Loading;
    }
    const uint64_t generation = generation_;
    lock.unlock();
    std::string why;
    std::shared_ptr<Texture> texture;
    uint64_t bytes = 0;
    try {
        if (auto picture = source_.load(id, why)) {
            if (replacement_compatible(id, *picture)) {
                texture = std::make_shared<Texture>();
                texture->width = picture->width;
                texture->height = picture->height;
                texture->levels = make_mip_levels(picture->width, picture->height, picture->argb);
                // The same content always gets the same replacement.
                texture->key = mix64(mix64(0x4942544558545552ull, id.content), (uint64_t(id.width) << 32) | id.height);
                for (const auto& level : texture->levels) bytes += level.size() * 4;
            } else {
                why = "dimensoes incompativeis com a textura original";
            }
        }
    } catch (const std::exception& e) { // no memory, for example: only this one is not replaced
        texture.reset();
        why = e.what();
    }
    std::vector<std::shared_ptr<const Texture>> released; // freed without the lock
    lock.lock();
    Entry& entry = entries_[id];
    if (!texture) {
        entry.state = Entry::State::Rejected;
        ++stats_.rejected;
        rejections_.push_back(id.text() + ": " + why);
        return;
    }
    ++stats_.loaded;
    entry.bytes = bytes;
    entry.state = Entry::State::None;
    if (generation == generation_ && fits(bytes)) {
        while (stats_.bytes + bytes > limits_.bytes) { // the one unused for longer leaves
            Entry* oldest = nullptr;
            for (auto& [other, e] : entries_)
                if (e.texture && e.lastUse + 1 < picture_ && (!oldest || e.lastUse < oldest->lastUse)) oldest = &e;
            if (!oldest) break;
            stats_.bytes -= oldest->bytes;
            ++stats_.dropped;
            released.push_back(std::move(oldest->texture));
            oldest->texture = nullptr;
            oldest->state = Entry::State::None;
        }
        if (stats_.bytes + bytes <= limits_.bytes) {
            entry.texture = std::move(texture);
            entry.state = Entry::State::Ready;
            entry.lastUse = picture_;
            stats_.bytes += bytes;
            stats_.mostBytes = std::max(stats_.mostBytes, stats_.bytes);
        }
    }
    lock.unlock();
    released.clear();
    texture.reset();
    lock.lock();
}

bool TextureReplacer::apply(RenderList& list) {
    if (!active_) return false;
    Lock lock(mutex_);
    ++picture_;
    if (known_.size() > limits_.known)
        std::erase_if(known_, [&](const auto& k) { return k.second.state != Known::State::Waiting && k.second.lastUse + 1 < picture_; });
    bool any = false;
    uint64_t shown = 0;
    for (auto& current : list.textures) {
        if (!current || current->levels.empty() || !source_.hasSize(current->width, current->height)) continue;
        const uint64_t key = current->key;
        if (const auto found = known_.find(key); found == known_.end()) {
            known_[key].lastUse = picture_;
            if (!request({current, {}}, lock)) known_.erase(key);
        }
        const auto found = known_.find(key);
        if (found == known_.end()) continue;
        found->second.lastUse = picture_;
        if (found->second.state != Known::State::Replaced) continue;
        const TextureId id = found->second.id;
        Entry& entry = entries_[id];
        entry.lastUse = picture_;
        if (entry.state == Entry::State::None && (!entry.bytes || fits(entry.bytes))) {
            entry.state = Entry::State::Loading;
            if (!request({nullptr, id}, lock)) entry.state = Entry::State::None;
        }
        if (entry.state != Entry::State::Ready) continue;
        // One not shown for a while goes to the card again: a few in each picture.
        if (!entry.lastShown || picture_ - entry.lastShown > kUploadedPictures) {
            if (shown && shown + entry.bytes > limits_.bytesPerPicture) continue;
            shown += entry.bytes;
        }
        entry.lastShown = picture_;
        current = entry.texture;
        any = true;
    }
    return any;
}

void TextureReplacer::reduce() {
    std::vector<std::shared_ptr<const Texture>> released;
    const std::lock_guard lock(mutex_);
    uint64_t used = 0;
    for (auto& [id, e] : entries_) {
        if (!e.texture) continue;
        if (e.lastShown == picture_) used += e.bytes;
        released.push_back(std::move(e.texture));
        e.texture = nullptr;
        e.state = Entry::State::None;
        e.lastShown = 0;
        ++stats_.dropped;
    }
    stats_.bytes = 0;
    limits_.bytes = std::min(limits_.bytes, used) / 2;
    ++generation_; // one being prepared now is not kept
}

void TextureReplacer::wait() {
    Lock lock(mutex_);
    idle_.wait(lock, [&] { return jobs_.empty() && !busy_; });
}

TextureReplacer::Stats TextureReplacer::stats() const {
    const std::lock_guard lock(mutex_);
    return stats_;
}

std::vector<std::string> TextureReplacer::rejections() const {
    const std::lock_guard lock(mutex_);
    return rejections_;
}

} // namespace ib::native::render

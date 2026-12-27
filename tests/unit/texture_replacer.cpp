// SPDX-License-Identifier: MIT
// IB17.5: the work of the texture replacements by picture, on made-up textures. Without a pack nothing is done; with
// one, each texture is identified and prepared once, in a limited memory, and new content at the same address of the
// video memory never shows the replacement of the content before it.
#include "ib/texture_replacement.hpp"
#include "system/pvr/pvr_render.hpp"

#include <atomic>
#include <bit>
#include <cstring>
#include <iostream>
#include <map>
#include <set>
#include <vector>

namespace {
using namespace ib::native::render;
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::cerr << "FAIL: " << what << '\n'; ++failures; }
}

// Replacements of twice the size and one colour.
struct Pack final : ITextureReplacements {
    std::map<std::string, uint32_t> colours;
    std::set<uint32_t> widths;
    mutable std::atomic<int> loads{0};
    void add(const TextureId& id, uint32_t colour) { colours[id.text()] = colour; widths.insert(id.width); }
    bool empty() const override { return colours.empty(); }
    bool hasSize(uint32_t w, uint32_t) const override { return widths.contains(w); }
    bool has(const TextureId& id) const override { return colours.contains(id.text()); }
    std::optional<ReplacementTexture> load(const TextureId& id, std::string&) const override {
        ++loads;
        return ReplacementTexture{id.width * 2, id.height * 2, std::vector<uint32_t>(size_t(id.width) * id.height * 4, colours.at(id.text()))};
    }
};
constexpr uint64_t kBytes = (16 * 16 + 8 * 8 + 4 * 4 + 2 * 2 + 1) * 4; // a replacement of an 8x8 texture

std::shared_ptr<const Texture> texture(uint32_t colour, uint32_t side = 8) {
    auto t = std::make_shared<Texture>();
    t->width = t->height = side;
    t->levels = {std::vector<uint32_t>(size_t(side) * side, colour)};
    t->key = (uint64_t(side) << 32) | colour;
    return t;
}
TextureId idOf(const Texture& t) { return texture_id(t.width, t.height, t.levels.front()); }
RenderList listOf(std::vector<std::shared_ptr<const Texture>> textures) {
    RenderList l;
    l.textures = std::move(textures);
    return l;
}
TextureReplacer::Limits atOnce(uint64_t bytes = 1u << 30) {
    TextureReplacer::Limits l;
    l.bytes = bytes;
    l.background = false;
    return l;
}

void withoutPack() {
    Pack none;
    TextureReplacer replacer(none);
    const auto a = texture(1);
    auto list = listOf({a});
    check(!replacer.active(), "without a pack there is nothing to do");
    for (int i = 0; i < 100; ++i) check(!replacer.apply(list), "no texture is replaced");
    check(list.textures[0] == a && replacer.stats().identified == 0 && none.loads == 0, "and no texture is identified");
}

void once() {
    Pack pack;
    const auto a = texture(1), b = texture(2), c = texture(3, 16);
    pack.add(idOf(*a), 0xff112233u);
    TextureReplacer replacer(pack, atOnce());
    std::shared_ptr<const Texture> first;
    for (int i = 0; i < 100; ++i) {
        auto list = listOf({a, b, c});
        check(replacer.apply(list), "the texture is replaced");
        if (!first) first = list.textures[0];
        check(first->width == 16 && first->levels.size() == 5 && first->levels[4][0] == 0xff112233u, "by the one of the pack, with mipmaps");
        check(list.textures[0] == first, "it is the same one in all the pictures");
        check(list.textures[1] == b && list.textures[2] == c, "the others stay");
    }
    const auto s = replacer.stats();
    check(pack.loads == 1 && s.loaded == 1, "one decoding and one chain of mipmaps in 100 pictures");
    check(s.identified == 2, "one identity by content, and none for a size that the pack does not have");
    // The same content at another address: another key, the same replacement.
    auto moved = std::make_shared<Texture>(*a);
    moved->key = 77;
    auto list = listOf({moved});
    check(replacer.apply(list) && list.textures[0] == first && pack.loads == 1, "the same content elsewhere shares it");
}

void background() {
    Pack pack;
    const auto a = texture(1);
    pack.add(idOf(*a), 5);
    TextureReplacer replacer(pack);
    auto list = listOf({a});
    check(!replacer.apply(list) && list.textures[0] == a, "the first picture does not wait");
    replacer.wait();
    check(replacer.apply(list) && list.textures[0]->width == 16, "and the replacement comes when it is ready");
    check(pack.loads == 1, "prepared once");
    TextureReplacer left(pack); // destroyed with work to do
    for (uint32_t i = 0; i < 50; ++i) { auto l = listOf({texture(100 + i), a}); left.apply(l); }
}

void memory() {
    Pack pack;
    std::vector<std::shared_ptr<const Texture>> t;
    for (uint32_t i = 0; i < 6; ++i) { t.push_back(texture(i + 1)); pack.add(idOf(*t[i]), i); }
    TextureReplacer replacer(pack, atOnce(3 * kBytes));
    auto crowded = listOf({t[0], t[1], t[2], t[3], t[4]});
    const auto shown = [](const RenderList& l) { size_t n = 0; for (const auto& x : l.textures) n += x->width == 16; return n; };
    replacer.apply(crowded);
    check(shown(crowded) == 3, "a picture that asks for more than the limit shows what fits");
    const int loads = pack.loads;
    for (int i = 0; i < 20; ++i) { auto l = listOf({t[0], t[1], t[2], t[3], t[4]}); replacer.apply(l); check(shown(l) == 3, "the same ones"); }
    check(pack.loads == loads, "without decoding the others again in each picture");
    for (int i = 0; i < 3; ++i) { auto l = listOf({t[5]}); replacer.apply(l); }
    auto later = listOf({t[5]});
    check(replacer.apply(later) && replacer.stats().dropped >= 1, "a new scene takes the place of the one before");
    for (int i = 0; i < 3; ++i) { auto l = listOf({t[0], t[3], t[4]}); replacer.apply(l); }
    auto back = listOf({t[0], t[3], t[4]});
    check(replacer.apply(back) && shown(back) == 3, "one that was released, or did not fit, comes back");
    check(replacer.stats().mostBytes <= 3 * kBytes, "the limit was never passed");

    auto limits = atOnce();
    limits.bytesPerPicture = 2 * kBytes;
    TextureReplacer slow(pack, limits);
    auto l = listOf({t[0], t[1], t[2], t[3], t[4]});
    slow.apply(l);
    const size_t one = shown(l);
    slow.apply(l = listOf({t[0], t[1], t[2], t[3], t[4]}));
    const size_t two = shown(l);
    slow.apply(l = listOf({t[0], t[1], t[2], t[3], t[4]}));
    check(one == 2 && two == 4 && shown(l) == 5, "a few new ones go to the card in each picture");
}

// The picture of a list with one textured square, by the way the game uses.
struct Card final : Backend {
    std::vector<RenderList> lists;
    uint32_t widest = 1u << 14; // a wider texture does not fit
    const char* name() const override { return "card"; }
    bool render(const RenderList& l, std::vector<uint32_t>& p) override {
        lists.push_back(l);
        for (const auto& t : l.textures) if (t->width > widest) return false;
        p.assign(size_t(l.frame.width) * l.frame.height, 0xff000000u);
        return true;
    }
};
struct Console {
    std::vector<uint8_t> vram = std::vector<uint8_t>(8u << 20);
    std::map<uint32_t, uint32_t> regs{{0x005f808c, 0x400u | (1u << 24)}, {0x005f8088, std::bit_cast<uint32_t>(0.0001f)}, {0x005f8048, 1},
                                      {0x005f804c, 160}, {0x005f8060, 0x200000}, {0x005f8068, 639u << 16}, {0x005f806c, 479u << 16},
                                      {0x005f813c, 19u | (14u << 16)}, {0x005f8098, 1}};
    ib::pvr::DisplayList list;
    Console() {
        ib::pvr::Strip s;
        s.isp = (7u << 29) | (1u << 25);
        s.tsp = 0x20800000u;                                 // 8x8
        s.tcw = (1u << 27) | (1u << 26) | (0x100000u >> 3);  // RGB565, in lines
        s.vertices = {{0, 0, 0.5f, 0, 0, ~0u}, {64, 0, 0.5f, 1, 0, ~0u}, {0, 64, 0.5f, 0, 1, ~0u}, {64, 64, 0.5f, 1, 1, ~0u}};
        list.strips = {s};
    }
    void paint(uint8_t value) { for (uint32_t bank : {0u, 0x400000u}) std::memset(&vram[bank + 0x80000], value, 64); }
    std::shared_ptr<const Texture> draw(Card& card, TextureReplacer* replacer, ib::pvr::RenderStats* stats = nullptr) {
        std::vector<uint32_t> pixels, high;
        const auto s = ib::pvr::renderPixels(list, [&](uint32_t r) { const auto i = regs.find(r); return i == regs.end() ? 0u : i->second; },
                                             vram, &card, pixels, {}, &high, {}, 0, replacer);
        if (stats) *stats = s;
        for (const auto& t : card.lists.back().textures) if (t->levels.size() == 5 || t->width == 8) return t;
        return nullptr;
    }
};

void sameAddress() {
    Console console;
    Card card;
    console.paint(0x11);
    const auto one = console.draw(card, nullptr);
    console.paint(0x22);
    const auto two = console.draw(card, nullptr);
    console.paint(0x33);
    const auto three = console.draw(card, nullptr);
    if (!one || !two || !three) { check(false, "the square has its texture"); return; }
    check(!(idOf(*one) == idOf(*two)), "the content changed at the same address");
    Pack pack;
    pack.add(idOf(*one), 0xff000001u);
    pack.add(idOf(*two), 0xff000002u);
    TextureReplacer replacer(pack, atOnce());
    const auto colour = [&](uint8_t content) {
        console.paint(content);
        const auto t = console.draw(card, &replacer);
        return t && t->width == 16 ? t->levels[0][0] : 0u;
    };
    for (int round = 0; round < 3; ++round) {
        check(colour(0x11) == 0xff000001u && colour(0x11) == 0xff000001u, "the first content has its replacement");
        check(colour(0x22) == 0xff000002u, "new content at the same address has another one");
        check(colour(0x33) == 0, "or the original, when the pack does not have it");
    }
    check(pack.loads == 2 && replacer.stats().identified == 3, "each content was prepared once");
}

void weakCard() {
    Console console;
    Card card;
    console.paint(0x11);
    const auto original = console.draw(card, nullptr);
    if (!original) { check(false, "the square has its texture"); return; }
    Pack pack;
    pack.add(idOf(*original), 1);
    TextureReplacer replacer(pack, atOnce());
    card.widest = 8;
    ib::pvr::RenderStats stats;
    check(console.draw(card, &replacer, &stats)->width == 8 && !stats.fallbacks, "a card without memory for the pack draws the originals");
    const size_t before = card.lists.size();
    for (int i = 0; i < 10; ++i) check(console.draw(card, &replacer, &stats)->width == 8 && !stats.fallbacks, "and goes on");
    check(card.lists.size() == before + 10, "without failing in each picture");
}
}

int main() {
    withoutPack();
    once();
    background();
    memory();
    sameAddress();
    weakCard();
    std::cout << (failures ? "texture replacer FAILED\n" : "texture replacer ok\n");
    return failures ? 1 : 0;
}

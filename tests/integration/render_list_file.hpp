// SPDX-License-Identifier: MIT
#pragma once
// A command list in a file, to draw the same picture of the game again with other qualities (IB17.4). The files
// hold the player's textures: they stay out of the repository.
#include "ib/render_list.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <type_traits>

namespace ib::test {
namespace render = native::render;

template <class T> void put(std::ostream& o, const T& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    o.write(reinterpret_cast<const char*>(&v), sizeof v);
}
template <class T> void take(std::istream& i, T& v) {
    static_assert(std::is_trivially_copyable_v<T>);
    i.read(reinterpret_cast<char*>(&v), sizeof v);
}
template <class T> void putAll(std::ostream& o, const std::vector<T>& v) {
    put(o, uint64_t(v.size()));
    o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * sizeof(T)));
}
template <class T> void takeAll(std::istream& i, std::vector<T>& v) {
    uint64_t n = 0;
    take(i, n);
    if (!i || n > (1u << 26)) throw std::runtime_error("damaged list");
    v.resize(size_t(n));
    i.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * sizeof(T)));
}

inline void saveList(const std::filesystem::path& file, const render::RenderList& l) {
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    put(o, l.frame);
    putAll(o, l.vertices);
    putAll(o, l.draws);
    put(o, uint64_t(l.textures.size()));
    for (const auto& t : l.textures) {
        put(o, t->width);
        put(o, t->height);
        put(o, t->key);
        put(o, uint64_t(t->levels.size()));
        for (const auto& level : t->levels) putAll(o, level);
    }
    if (!o) throw std::runtime_error("cannot write " + file.string());
}

inline render::RenderList readList(const std::filesystem::path& file) {
    std::ifstream i(file, std::ios::binary);
    render::RenderList l;
    take(i, l.frame);
    takeAll(i, l.vertices);
    takeAll(i, l.draws);
    uint64_t textures = 0;
    take(i, textures);
    for (uint64_t n = 0; i && n < textures; ++n) {
        auto t = std::make_shared<render::Texture>();
        uint64_t levels = 0;
        take(i, t->width);
        take(i, t->height);
        take(i, t->key);
        take(i, levels);
        for (uint64_t k = 0; i && k < levels; ++k) takeAll(i, t->levels.emplace_back());
        l.textures.push_back(std::move(t));
    }
    if (!i) throw std::runtime_error("cannot read " + file.string());
    return l;
}

} // namespace ib::test

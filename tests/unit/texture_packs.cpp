#include "ib/texture_packs.hpp"

#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace ib::native::render;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    std::cout << (ok ? "ok      " : "FAILED  ") << what << '\n';
    failures += !ok;
}

const uint8_t png2[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,2,8,6,0,0,0,114,182,13,36,0,0,0,20,73,68,65,84,120,156,99,248,207,192,240,31,4,89,24,193,52,3,3,0,62,255,6,0,250,92,19,176,0,0,0,0,73,69,78,68,174,66,96,130};
const uint8_t png4[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,4,0,0,0,4,8,6,0,0,0,169,241,158,126,0,0,0,21,73,68,65,84,120,156,99,252,255,159,225,63,3,18,96,66,230,16,39,0,0,197,143,3,5,239,207,32,57,0,0,0,0,73,69,78,68,174,66,96,130};

void write(const std::filesystem::path& path, const uint8_t* data, size_t size) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data), std::streamsize(size));
}

struct Fake final : ITextureReplacements {
    const ReplacementTexture* value = nullptr;
    Fake() = default;
    explicit Fake(const ReplacementTexture* replacement) : value(replacement) {}
    const ReplacementTexture* find(const TextureId&) override { return value; }
};

std::shared_ptr<Texture> originalTexture() {
    auto texture = std::make_shared<Texture>();
    texture->width = texture->height = 2;
    texture->key = 123;
    texture->levels = {{0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xffffffffu}};
    return texture;
}

} // namespace

int main() {
    const std::vector<uint32_t> original{0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xffffffffu};
    const TextureId id = texture_id(2, 2, original);
    check(texture_id(2, 2, original) == id, "texture id is deterministic");
    check(parse_texture_id(id.text()) == id, "canonical texture id round trip");
    check(!parse_texture_id("2x2-0"), "invalid texture id is rejected");

    ReplacementTexture replacement{4, 4, std::vector<uint32_t>(16, 0xffffff00u)};
    check(replacement_compatible(id, replacement), "integer 2x replacement is compatible");
    ReplacementTexture wrong{2, 4, std::vector<uint32_t>(8, 0xffffffffu)};
    check(!replacement_compatible(id, wrong), "different aspect ratio is rejected");

    const auto levels = make_mip_levels(replacement.width, replacement.height, replacement.argb);
    check(levels.size() == 3 && levels[1].size() == 4 && levels[2].size() == 1,
          "mip chain has 4x4, 2x2 and 1x1");
    check(levels.back().front() == 0xffffff00u, "mip generation preserves the synthetic colour");

    RenderList list;
    list.textures.push_back(originalTexture());
    Fake fake{&replacement};
    apply_texture_replacements(list, fake);
    check(list.textures[0]->width == 4 && list.textures[0]->height == 4,
          "compatible replacement changes the texture");
    check(list.textures[0]->levels.size() == 3 && list.textures[0]->key != 123,
          "replacement gets its own mip chain and cache key");

    RenderList plain;
    plain.textures.push_back(originalTexture());
    Fake empty;
    apply_texture_replacements(plain, empty);
    check(plain.textures[0]->width == 2 && plain.textures[0]->key == 123,
          "without a replacement the original is unchanged");

    const auto root = std::filesystem::temp_directory_path() / "ib-texture-packs-test";
    const auto package = root / "pacote";
    const auto textures = package / "texturas";
    write(textures / (id.text() + ".png"), png4, sizeof png4);
    write(textures / "nome-invalido.png", png2, sizeof png2);
    std::vector<std::string> problems;
    auto packs = TexturePacks::from_dirs({TexturePacks::Package{"pacote", package, 0}}, &problems);
    check(!packs.empty() && packs.stats().bad_names == 1, "pack indexes valid PNG and ignores a bad name");
    const ReplacementTexture* loaded = packs.find(id);
    check(loaded && loaded->width == 4 && loaded->height == 4 && loaded->argb.size() == 16,
          "PNG is decoded lazily as ARGB8888");
    check(loaded && loaded->argb.front() == 0xffffff00u, "PNG channels are converted to ARGB");

    RenderList packed;
    packed.textures.push_back(originalTexture());
    apply_texture_replacements(packed, packs);
    check(packed.textures[0]->width == 4, "pack replacement is applied to the render list");

    const TextureId unknown = texture_id(2, 2, std::vector<uint32_t>{1, 2, 3, 4});
    check(packs.find(unknown) == nullptr, "unknown content keeps the original");

    std::filesystem::remove(textures / (id.text() + ".png"));
    std::filesystem::remove(textures / "nome-invalido.png");
    std::filesystem::remove(textures);
    std::filesystem::remove(package);
    std::filesystem::remove(root);
    return failures ? 1 : 0;
}

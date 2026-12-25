// SPDX-License-Identifier: MIT
// Development tool (IB17.4): draws a command list saved by ib_dev_shots (IB_LIST_FILES=1) on the card with each
// quality given and says how long a picture takes.
#include "render_list_file.hpp"

#include "ib/vulkan_backend.hpp"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <sstream>

namespace {
ib::native::render::Quality readQuality(const std::string& text) {
    ib::native::render::Quality q;
    char comma = 0;
    int contact = 0;
    std::istringstream in(text);
    if (!(in >> q.scale >> comma >> q.samples >> comma >> q.anisotropy >> comma >> contact)) throw std::runtime_error("bad quality: " + text);
    q.contact = contact != 0;
    return q;
}
}

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "usage: ib_dev_quality LIST OUTPUT_DIR SCALE,SAMPLES,ANISOTROPY,CONTACT...\n"
                     "writes OUTPUT_DIR/<list>_<quality>_<width>x<height>.rgba\n";
        return 2;
    }
    try {
        const std::filesystem::path file = argv[1], out = argv[2];
        const auto list = ib::test::readList(file);
        std::filesystem::create_directories(out);
        ib::native::render::VulkanBackend card;
        if (!card.available()) throw std::runtime_error("no Vulkan 1.3 card");
        std::cout << card.device() << ": up to " << card.maxSamples() << " samples, anisotropy " << card.maxAnisotropy() << '\n';
        for (int i = 3; i < argc; ++i) {
            const auto q = readQuality(argv[i]);
            std::vector<uint32_t> native, high;
            double best = 1e9;
            for (int n = 0; n < 20; ++n) { // the first ones upload the textures and build the pipelines
                const auto start = std::chrono::steady_clock::now();
                if (!card.renderHigh(list, q, native, high)) throw std::runtime_error("the card did not draw");
                best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
            }
            const auto& picture = high.empty() ? native : high;
            const unsigned scale = high.empty() ? 1 : q.scale;
            char name[160];
            std::snprintf(name, sizeof name, "%s_%u-%u-%u-%u_%ux%u.rgba", file.stem().string().c_str(), q.scale, q.samples, q.anisotropy,
                          unsigned(q.contact), list.frame.width * scale, list.frame.height * scale);
            std::ofstream o(out / name, std::ios::binary | std::ios::trunc);
            o.write(reinterpret_cast<const char*>(picture.data()), std::streamsize(picture.size() * 4));
            if (!o) throw std::runtime_error("cannot write the picture");
            std::printf("%s  %.2f ms%s\n", name, best, card.simplified() ? "  (without the enhancements)" : "");
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

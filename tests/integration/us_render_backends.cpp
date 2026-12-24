// SPDX-License-Identifier: MIT
// IB13 validation host: plays the IB06 route and, for every Nth frame,
// executes the same command list with the software model and with Vulkan,
// comparing the pixels and the time each takes.
#include "ib/port/providers.hpp"
#include "ib/vulkan_backend.hpp"
#include "system/machine/hybrid_machine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using clock_type = std::chrono::steady_clock;

namespace {
double ms(clock_type::time_point a) { return std::chrono::duration<double, std::milli>(clock_type::now() - a).count(); }
}

int main(int argc, char** argv) {
    if (argc != 7) {
        std::cerr << "usage: ib_us_render_backends ENTRY ROUTE GDI FLASH EVERY_NTH_FRAME OUTPUT_DIR\n";
        return 2;
    }
    try {
        std::vector<std::pair<uint32_t, uint32_t>> buttons, stick;
        uint32_t end = 0;
        {
            std::ifstream in(argv[2]);
            std::string w;
            uint32_t a, b;
            while (in >> w) {
                if (w == "press" && in >> a >> std::hex >> b >> std::dec) buttons.emplace_back(a, b);
                else if (w == "stick" && in >> a >> std::hex >> b >> std::dec) stick.emplace_back(a, b);
                else if (w == "capture" && in >> a) end = std::max(end, a);
                else if ((w == "every" || w == "max") && in >> a) {}
            }
        }
        const unsigned every = unsigned(std::stoul(argv[5]));
        const fs::path output = argv[6];
        fs::create_directories(output);
        ib::native::render::VulkanBackend vulkan;
        if (!vulkan.available()) { std::cerr << "no Vulkan 1.3 device\n"; return 1; }
        std::cout << "device: " << vulkan.device() << '\n';
        ib::boot::HybridMachine m({argv[1], argv[3], argv[4]});
        uint32_t polls = 0;
        ib::port::FunctionPad pad([&] {
            ++polls;
            uint32_t pressed = 0, xy = 0x8080;
            for (auto& [p, v] : buttons) if (p <= polls) pressed = v;
            for (auto& [p, v] : stick) if (p <= polls) xy = v;
            ib::port::PadState s;
            s.buttons = uint16_t(pressed);
            s.stickX = uint8_t(xy);
            s.stickY = uint8_t(xy >> 8);
            return s;
        });
        m.bus.pad = &pad;
        uint64_t frames = 0, compared = 0, failures = 0, worstRender = 0;
        double worst = 99, sum = 0, softMs = 0, listMs = 0, gpuMs = 0, worstFar = 0;
        m.bus.onDisplayList = [&](const ib::pvr::DisplayList& list) {
            if (frames++ % every) return;
            auto read = [&](uint32_t r) { return m.bus.reg(r); };
            auto t0 = clock_type::now();
            uint32_t w = 0, h = 0;
            const auto soft = ib::pvr::renderSoftware(list, read, m.bus.vram, w, h);
            softMs += ms(t0);
            t0 = clock_type::now();
            const auto commands = ib::pvr::buildRenderList(list, read, m.bus.vram);
            listMs += ms(t0);
            t0 = clock_type::now();
            std::vector<uint32_t> gpu;
            const bool ok = vulkan.render(commands, gpu);
            gpuMs += ms(t0);
            if (!ok || gpu.size() != soft.size()) { ++failures; return; }
            double se = 0;
            size_t far = 0;
            for (size_t i = 0; i < soft.size(); ++i) {
                int worstChannel = 0;
                for (int c = 0; c < 3; ++c) {
                    const int d = int((soft[i] >> (8 * c)) & 255) - int((gpu[i] >> (8 * c)) & 255);
                    se += double(d) * d;
                    worstChannel = std::max(worstChannel, std::abs(d));
                }
                far += worstChannel > 32;
            }
            const double mse = se / (soft.size() * 3.0);
            const double psnr = mse == 0 ? 99 : 10 * std::log10(255.0 * 255.0 / mse);
            const double farShare = double(far) / double(soft.size());
            if (psnr < worst) {
                worst = psnr;
                worstRender = frames;
                std::ofstream(output / "worst_software.rgba", std::ios::binary)
                    .write(reinterpret_cast<const char*>(soft.data()), std::streamsize(soft.size() * 4));
                std::ofstream(output / "worst_vulkan.rgba", std::ios::binary)
                    .write(reinterpret_cast<const char*>(gpu.data()), std::streamsize(gpu.size() * 4));
            }
            worstFar = std::max(worstFar, farShare);
            sum += psnr;
            ++compared;
        };
        while (polls < end) {
            if (m.bus.fields > 8000) throw std::runtime_error("field budget exceeded");
            m.step();
        }
        std::cout << "frames=" << frames << " compared=" << compared << " failures=" << failures << '\n'
                  << "psnr worst=" << worst << " (render " << worstRender << ") mean=" << (compared ? sum / compared : 0)
                  << " worst_far_share=" << worstFar << '\n'
                  << "ms_per_frame software=" << (compared ? softMs / compared : 0)
                  << " command_list=" << (compared ? listMs / compared : 0)
                  << " vulkan=" << (compared ? gpuMs / compared : 0) << '\n';
        // Documented tolerance: every compared frame at 30 dB or more, at most 2% of pixels more than 32 apart.
        return compared > 0 && failures == 0 && worst >= 30.0 && worstFar <= 0.02 ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

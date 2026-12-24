// SPDX-License-Identifier: MIT
// IB15.5: ib-recomp --sites compiles the device access of each listed instruction as a named
// native service operation, and refuses a site without exactly one bus access. Synthetic image.
// usage: ib_recomp_sites_tests IB_RECOMP WORK_DIR
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

namespace {
int failures = 0;
void check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL: %s\n", what); ++failures; }
}
void writeText(const fs::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; }
std::string generated(const fs::path& dir) {
    std::string all;
    for (const auto& e : fs::directory_iterator(dir)) {
        std::ifstream f(e.path(), std::ios::binary);
        all.append(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    }
    return all;
}
int run(const fs::path& recomp, const fs::path& table, const fs::path& image, const fs::path& out) {
    const std::string q = "\"";
    std::string cmd = q + recomp.string() + q + " --sites " + q + table.string() + q + " 8c010000 " + q + image.string() +
                      q + " " + q + out.string() + q;
#ifdef _WIN32
    cmd = q + cmd + q; // cmd.exe strips the outer quotes
#endif
    return std::system(cmd.c_str());
}
}

int main(int argc, char** argv) {
    if (argc != 3) { std::printf("usage: ib_recomp_sites_tests IB_RECOMP WORK_DIR\n"); return 2; }
    const fs::path recomp = argv[1], work = argv[2];
    fs::remove_all(work);
    fs::create_directories(work);
    // mov.l @r1,r0 ; mov.w r2,@r3 ; rts ; nop
    const unsigned char code[] = {0x12, 0x60, 0x21, 0x23, 0x0b, 0x00, 0x09, 0x00};
    std::ofstream(work / "image.bin", std::ios::binary).write(reinterpret_cast<const char*>(code), sizeof code);
    writeText(work / "ok.tsv", "# sites\n8c010000 7 interrupts  # a05f6900\nac010002 14 video\n");
    writeText(work / "bad.tsv", "8c010006 7 interrupts\n");
    writeText(work / "outside.tsv", "8c00fffe 7 interrupts\n");

    check(run(recomp, work / "ok.tsv", work / "image.bin", work / "ok") == 0, "a valid table translates");
    const std::string text = generated(work / "ok");
    check(text.find("bus.serviceRead(7u, 4, r[1])") != std::string::npos, "the read becomes the service read");
    check(text.find("bus.serviceWrite(14u, 2, r[3], ") != std::string::npos,
          "the write (listed in another mirror) becomes the service write");
    check(text.find("bus.load32(") == std::string::npos && text.find("bus.store16(") == std::string::npos,
          "no plain access remains at the sites");
    check(run(recomp, work / "bad.tsv", work / "image.bin", work / "bad") != 0, "a site without a bus access is refused");
    check(run(recomp, work / "outside.tsv", work / "image.bin", work / "outside") != 0, "a site outside the image is refused");
    if (failures) return 1;
    std::printf("recomp sites ok\n");
    return 0;
}

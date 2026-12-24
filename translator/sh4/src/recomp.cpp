// SPDX-License-Identifier: MIT
#include "aot_emit.hpp"
#include "sh4/ops.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>
#include <string>
#include <sstream>
#include <map>

namespace {
using namespace hh::sh4;
using ib::codegen::hex;
namespace fs = std::filesystem;
constexpr unsigned pageWords = 128, partWords = 8192;
// Namespace of the generated functions: ib::image for the boot file, another one for
// a second image (IB15: the IP.BIN bootstrap) linked into the same executable.
std::string nameSpace = "ib::image";
std::string preamble() {
    return "#include \"sh4/image.hpp\"\n#include \"sh4/mac.hpp\"\n#include \"sh4/fpu_ops.hpp\"\n#include <stdexcept>\n"
           // One test per instruction: only the replay tests stop inside a block.
           "#ifdef IB_IMAGE_STOP_CHECKS\n"
           "#define IB_STOP_AT(offset) if (stop == offset) { s.pc = alias + offset; s.set_t(t); return; }\n"
           "#else\n#define IB_STOP_AT(offset)\n#endif\n"
           "#ifndef IB_SITE\n#define IB_SITE(address) ((void)0)\n#endif\nnamespace " +
           nameSpace + " {\nusing namespace hh::sh4;\n";
}
constexpr auto parameters = "(Sh4State& s, Sh4Bus& bus, unsigned index, std::uint32_t alias, std::uint32_t stop)";

std::ofstream output(const fs::path& path) {
    std::ofstream stream(path, std::ios::binary);
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    return stream;
}

struct Coverage { unsigned illegal{}, badSlot{}, dynamic{}, regular{}; };

void emitAt(std::ostream& out, std::ostream& branches, const std::vector<uint16_t>& words,
            unsigned i, Coverage& counts) {
    const auto opcode = words[i];
    const auto* info = lookup(opcode);
    const auto pc = i * 2u;
    const auto address = [](unsigned offset) { return "(alias + " + hex(offset) + ")"; };
    auto fault = [&](const char* message) {
        out << "s.set_t(t); s.pc = " << address(pc) << "; throw std::runtime_error(\"" << message << "\");\n";
    };
    out << "case " << i % pageWords << ": {\n";
    out << "IB_STOP_AT(" << pc << "u)\n";
    if (!info) {
        ++counts.illegal;
        fault("illegal SH-4 instruction");
    } else if (info->op == Op::OP_TRAPA || info->op == Op::OP_SLEEP) {
        const bool trap = info->op == Op::OP_TRAPA;
        const auto hook = trap ? "on_trapa" : "on_sleep";
        out << "s.set_t(t); s.pc = " << address(pc) << ";\n"
            << "if (!s." << hook << ") throw std::runtime_error(\"missing SH-4 " << hook << " handler\");\n"
            << "s." << hook << "(s" << (trap ? ", " + hex(opcode & 255u) : "") << ");\n";
        if (trap) out << "if (s.pc == " << address(pc) << ") throw std::runtime_error(\"trap handler supplied no destination\");\n";
        else out << "if (s.pc == " << address(pc) << ") s.pc += 2;\n";
        out << "return;\n";
        ++counts.regular;
    } else if (info->has_delay_slot || info->fmt == OperandFmt::branch_disp8) {
        const auto* slot = i + 1 < words.size() ? lookup(words[i + 1]) : nullptr;
        if (info->has_delay_slot && (!slot || illegalInDelaySlot(*slot, words[i + 1]))) {
            ++counts.badSlot;
            fault("invalid SH-4 delay slot");
        } else {
            const auto d = decode(opcode);
            const auto reg = "r[" + std::to_string(d.rn) + "]";
            const auto ret = address(pc + 4);
            std::string target;
            switch (info->op) {
            case Op::OP_BRA: case Op::OP_BSR: target = address(pc + 4 + 2u * d.disp12); break;
            case Op::OP_BRAF: case Op::OP_BSRF: target = ret + " + " + reg; break;
            case Op::OP_JMP: case Op::OP_JSR: target = reg; break;
            case Op::OP_RTS: target = "s.pr"; break;
            case Op::OP_RTE: target = "s.spc"; break;
            case Op::OP_BT: case Op::OP_BT_S: case Op::OP_BF: case Op::OP_BF_S:
                target = std::string(info->op == Op::OP_BT || info->op == Op::OP_BT_S ? "t" : "!t") +
                         " ? " + address(pc + 4 + 2u * d.imm8) + " : " + address(pc + (info->has_delay_slot ? 4 : 2));
                break;
            default: throw std::runtime_error("unknown transfer at offset " + hex(pc));
            }
            if (info->fmt == OperandFmt::jump_abs || info->fmt == OperandFmt::branch_reg ||
                info->op == Op::OP_RTS || info->op == Op::OP_RTE) {
                ++counts.dynamic;
                branches << hex(pc) << '\t' << info->mnemonic << '\n';
            }
            out << "const std::uint32_t target = " << target << ";\n";
            if (info->op == Op::OP_BSR || info->op == Op::OP_BSRF || info->op == Op::OP_JSR)
                out << "s.pr = " << ret << ";\n";
            if (info->op == Op::OP_RTE) out << "s.set_sr(s.ssr); t = s.t();\n";
            if (info->has_delay_slot) ib::codegen::emitRegisterOperation(out, words[i + 1], pc + 2, true, true);
            out << "s.pc = target; s.set_t(t); return;\n";
            ++counts.regular;
        }
    } else {
        ib::codegen::emitRegisterOperation(out, opcode, pc, false, true);
        ++counts.regular;
    }
    out << "}\n";
}

void generate(const std::vector<uint16_t>& words, const fs::path& dir) {
    auto router = output(dir / "dispatch.cpp");
    auto branches = output(dir / "dynamic.tsv");
    branches << "image_byte_offset\toperation\n";
    router << preamble();
    Coverage counts;
    const auto total = static_cast<unsigned>(words.size());
    for (unsigned first = 0; first < total; first += partWords) {
        const auto part = first / partWords;
        const auto last = std::min(total, first + partWords);
        auto out = output(dir / ("part_" + std::to_string(part) + ".cpp"));
        out << preamble();
        for (auto page = first; page < last; page += pageWords) {
            const auto end = std::min(last, page + pageWords);
            out << "void page_" << page / pageWords << parameters << " {\n"
                << "auto& r = s.r; bool t = s.t();\nswitch (index % " << pageWords << ") {\n";
            for (auto i = page; i < end; ++i) {
                try { emitAt(out, branches, words, i, counts); }
                catch (const std::runtime_error& e) { throw std::runtime_error(hex(i * 2) + ": " + e.what()); }
            }
            out << "}\ns.pc = alias + " << hex(end * 2) << "; s.set_t(t);\n}\n";
        }
        out << "}\n";
        out.close();
    }
    // One table of page functions: a block costs one indirect call and one jump.
    for (unsigned page = 0; page * pageWords < total; ++page) router << "void page_" << page << parameters << ";\n";
    router << "using Page = void(*)" << parameters << ";\nstatic constexpr Page pages[] = {\n";
    for (unsigned page = 0; page * pageWords < total; ++page) router << "page_" << page << ",\n";
    router << "};\n";
    // The image words (IB15): code copied to RAM and the bootstrap are checked against them.
    router << "extern const std::uint32_t wordCount = " << total << "u;\nextern const std::uint16_t words[] = {";
    for (unsigned i = 0; i < total; ++i) router << (i == 0 ? "\n" : i % 16 ? "," : ",\n") << words[i];
    router << "};\n";
    router << "bool runBlock(Sh4State& s, Sh4Bus& bus, std::uint32_t base, std::uint32_t stopBefore) {\n"
           << "#ifndef IB_IMAGE_STOP_CHECKS\nif (stopBefore != UINT32_MAX) throw std::logic_error(\"image built without stop checks\");\n#endif\n"
           << "if ((base & 3u) || s.pc < base) return false;\n"
           << "const unsigned offset = s.pc - base;\nif ((offset & 1u) || offset >= " << hex(total * 2) << ") return false;\n"
           << "pages[offset / " << pageWords * 2 << "](s,bus,offset / 2,base,stopBefore-base);\nreturn true;\n}\n}\n";
    router.close();
    branches.close();
    auto report = output(dir / "coverage.pending");
    report << "image_words=" << total << "\ntranslated_positions=" << counts.regular
           << "\nillegal_encodings=" << counts.illegal << "\ninvalid_delay_slots=" << counts.badSlot
           << "\ndynamic_transfer_positions=" << counts.dynamic << '\n';
    report.close();
    fs::rename(dir / "coverage.pending", dir / "coverage.txt");
}
// IB15: the AICA sound driver (ARM7, ARM state) compiled word by word. Each
// word becomes a call of Arm7::execute with the address and the word as
// template constants, so the compiler resolves the decoding; at run time the
// word in sound RAM is compared with the compiled one before it runs.
void generateArm7(const std::vector<uint32_t>& words, const fs::path& dir) {
    constexpr unsigned armPart = 2048;
    const auto total = static_cast<unsigned>(words.size());
    auto router = output(dir / "driver.cpp");
    router << "#include \"system/aica/arm7.hpp\"\nnamespace ib::sound {\n";
    for (unsigned first = 0; first < total; first += armPart) {
        const auto part = first / armPart;
        auto out = output(dir / ("driver_" + std::to_string(part) + ".cpp"));
        out << "#include \"system/aica/arm7.hpp\"\nnamespace ib::sound {\nnamespace {\n"
               // One small function per word (its own stack frame); execute() is inlined into it.
               "template <std::uint32_t A, std::uint32_t I> IB_ARM_NOINLINE unsigned op(ib::aica::Arm7& c) { return c.execute(A, I); }\n}\n"
               "bool driver_" << part << "(ib::aica::Arm7& c, unsigned index, unsigned& cycles) {\nswitch (index) {\n";
        for (unsigned i = first; i < std::min(total, first + armPart); ++i) {
            const auto a = hex(i * 4u), w = hex(words[i]);
            out << "case " << i << ": if (c.fetch(" << a << ") != " << w << ") return false; cycles = op<" << a << ", " << w
                << ">(c); return true;\n";
        }
        out << "}\nreturn false;\n}\n}\n";
        out.close();
        router << "bool driver_" << part << "(ib::aica::Arm7&, unsigned, unsigned&);\n";
    }
    router << "bool runDriver(ib::aica::Arm7& c, std::uint32_t addr, unsigned& cycles) {\n"
           << "if ((addr & 3u) || addr >= " << hex(total * 4u) << ") return false;\n"
           << "const unsigned index = addr >> 2;\nswitch (index / " << armPart << ") {\n";
    for (unsigned first = 0; first < total; first += armPart)
        router << "case " << first / armPart << ": return driver_" << first / armPart << "(c, index, cycles);\n";
    router << "}\nreturn false;\n}\n}\n";
    router.close();
    auto report = output(dir / "coverage.pending");
    report << "arm7_words=" << total << "\n";
    report.close();
    fs::rename(dir / "coverage.pending", dir / "coverage.txt");
}
} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        if (argc == 4 && fs::path(argv[1]) == fs::path("--arm7")) {
            std::ifstream input(fs::path(argv[2]), std::ios::binary | std::ios::ate);
            const std::streamoff bytes = input.tellg();
            if (bytes <= 0 || bytes % 4 || bytes > (2 << 20))
                throw std::runtime_error("expected a sound driver of whole little-endian ARM words (at most 2 MB)");
            input.seekg(0);
            std::vector<uint32_t> words(static_cast<std::size_t>(bytes / 4));
            for (auto& word : words) {
                unsigned char b[4];
                if (!input.read(reinterpret_cast<char*>(b), 4)) throw std::runtime_error("incomplete driver");
                word = uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
            }
            const fs::path dest(argv[3]);
            if (!fs::create_directory(dest)) throw std::runtime_error("expected a new output directory");
            generateArm7(words, dest);
            return 0;
        }
        int first = 1;
        // IB15.5: --sites FILE BASE ... : device accesses compiled as native service calls.
        // Lines "address service [name] [# comment]"; addresses in any mirror of the load base.
        std::map<std::uint32_t, std::uint32_t> table;
        if (argc >= 6 && fs::path(argv[1]) == fs::path("--sites")) {
            std::ifstream sites{fs::path(argv[2])};
            if (!sites) throw std::runtime_error("cannot read the native sites table");
            const std::uint32_t base = std::uint32_t(std::stoul(fs::path(argv[3]).string(), nullptr, 16)) & 0x1fffffffu;
            for (std::string line; std::getline(sites, line);) {
                if (line.empty() || line[0] == '#') continue;
                std::istringstream fields(line);
                std::string address, id;
                if (!(fields >> address >> id)) throw std::runtime_error("invalid native sites line: " + line);
                const std::uint32_t pc = std::uint32_t(std::stoul(address, nullptr, 16)) & 0x1fffffffu;
                const unsigned long service = std::stoul(id);
                if (pc < base || (pc & 1)) throw std::runtime_error("native site outside the image: " + address);
                if (service == 0 || service > 0xffff) throw std::runtime_error("invalid native service: " + line);
                table[pc - base] = std::uint32_t(service);
            }
            argv += 3;
            argc -= 3;
        }
        if (argc == 5 && fs::path(argv[1]) == fs::path("--namespace")) {
            const fs::path ns(argv[2]);
            nameSpace = ns.string();
            if (nameSpace.empty() || nameSpace.find_first_not_of("abcdefghijklmnopqrstuvwxyz_:0123456789") != std::string::npos)
                throw std::runtime_error("invalid namespace");
            first = 3;
        } else if (argc != 3)
            throw std::runtime_error("usage: ib-recomp [--sites TABLE BASE] [--namespace NAME] INPUT_BINARY NEW_OUTPUT_DIRECTORY\n"
                                     "       ib-recomp --arm7 SOUND_DRIVER NEW_OUTPUT_DIRECTORY");
        std::ifstream input(fs::path(argv[first]), std::ios::binary | std::ios::ate);
        const std::streamoff bytes = input.tellg();
        if (bytes <= 0 || bytes % 2 || bytes > UINT32_MAX - 2)
            throw std::runtime_error("expected a nonempty image of whole little-endian SH-4 words");
        input.seekg(0);
        std::vector<uint16_t> words(static_cast<std::size_t>(bytes / 2));
        for (auto& word : words) {
            unsigned char pair[2];
            if (!input.read(reinterpret_cast<char*>(pair), 2)) throw std::runtime_error("incomplete image");
            word = uint16_t(pair[0] | unsigned(pair[1]) << 8);
        }
        if (!table.empty() && table.rbegin()->first >= 2 * words.size())
            throw std::runtime_error("native site outside the image");
        ib::codegen::setNativeSites(table);
        const fs::path dest(argv[first + 1]);
        if (!fs::create_directory(dest)) throw std::runtime_error("expected a new output directory");
        generate(words, dest);
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}

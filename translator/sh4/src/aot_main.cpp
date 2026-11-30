#include "aot_emit.hpp"
#include "sh4/aot_standalone.hpp"
#include "sh4/ops.hpp"
#include <array>
#include <bit>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace hh::sh4;

using ib::codegen::hex;
using ib::codegen::emitRegisterOperation;

std::int64_t directTarget(int index, std::int32_t displacement) {
    return static_cast<std::int64_t>(index) + 2 + displacement;
}

bool isConditionalBranch(const InstrInfo& info) {
    return info.fmt == OperandFmt::branch_disp8;
}

bool isIndirectTransfer(Op op) {
    return op == Op::OP_JSR || op == Op::OP_BSRF || op == Op::OP_JMP || op == Op::OP_BRAF;
}

std::int64_t localBranchTarget(int index, const InstrInfo& info, const Decoded& decoded, int count) {
    const auto target = directTarget(index, isConditionalBranch(info) ? decoded.imm8 : decoded.disp12);
    if (target < 0 || target >= count) throw std::runtime_error("branch target outside input");
    return target;
}

// An empty set means the value is unknown. Bound the amount of work at each transfer.
class Candidates {
public:
    static constexpr unsigned limit = 16;
    Candidates() = default;
    Candidates(std::uint32_t value) : values_{value}, count_(1) {}

    std::span<const std::uint32_t> values() const { return {values_.data(), count_}; }

    bool insert(std::uint32_t value) {
        for (const auto existing : values()) {
            if (existing == value) return true;
        }
        if (count_ == limit) return false;
        values_[count_++] = value;
        return true;
    }

    Candidates transform(auto operation) const {
        Candidates result;
        for (const auto value : values()) result.insert(operation(value));
        return result;
    }

    Candidates plus(const Candidates& other) const {
        if (other.count_ == 1) {
            return transform([offset = other.values_[0]](auto value) { return value + offset; });
        }
        if (count_ == 1) {
            return other.transform([offset = values_[0]](auto value) { return value + offset; });
        }
        // The sets may be correlated. Do not invent combinations of two unknown choices.
        return {};
    }

    Candidates doubled() const {
        return transform([](auto value) { return value + value; });
    }

    Candidates maskedBy(std::uint32_t mask) const {
        if (count_ != 0) return transform([mask](auto value) { return value & mask; });
        if (std::popcount(mask) >= std::bit_width(limit)) return {};
        Candidates result;
        // Every submask is a possible result, including zero.
        for (auto subset = mask;; subset = (subset - 1) & mask) {
            result.insert(subset);
            if (subset == 0) break;
        }
        return result;
    }

    Candidates intersectBits(const Candidates& other) const {
        if (count_ == 1) return other.maskedBy(values_[0]);
        if (other.count_ == 1) return maskedBy(other.values_[0]);
        if (count_ != 0 && other.count_ != 0 &&
            (possibleBits() & other.possibleBits()) == 0) {
            return Candidates(0);
        }
        return {};
    }

private:
    std::uint32_t possibleBits() const {
        std::uint32_t bits = 0;
        for (const auto value : values()) bits |= value;
        return bits;
    }

    std::array<std::uint32_t, limit> values_{};
    unsigned count_ = 0;
};

struct IndirectSite {
    std::size_t index;
    Candidates targets;
};

struct Flow {
    std::vector<bool> reachable;
    std::set<int> entries;
    bool hasIndirectTransfer = false;
    std::vector<IndirectSite> indirectSites;
};

bool discoverDirectFlow(const std::vector<std::uint16_t>& words, Flow& flow,
                        std::vector<bool>& blockStart, std::vector<int>& pending,
                        std::map<int, int>& retainedJoins,
                        std::map<int, std::string>& errors) {
    const int count = static_cast<int>(words.size());
    bool foundJoin = false;
    const auto queueBlock = [&](int index, int predecessor) {
        if (index == count) return;
        if (flow.reachable[index] && !blockStart[index]) {
            retainedJoins.emplace(index, predecessor);
            foundJoin = true;
        }
        blockStart[index] = true;
        pending.push_back(index);
    };
    while (!pending.empty()) {
        const int index = pending.back();
        pending.pop_back();
        if (index == count || flow.reachable[index]) continue;
        flow.reachable[index] = true;
        try {
            const auto opcode = words[index];
            const auto* info = lookup(opcode);
            if (!info) throw std::runtime_error("illegal instruction");
            if (info->has_delay_slot && index + 1 == count) throw std::runtime_error("missing delay slot");
            flow.hasIndirectTransfer |= isIndirectTransfer(info->op);
            const int next = index + (info->has_delay_slot ? 2 : 1);
            if (info->op == Op::OP_BRA || isConditionalBranch(*info)) {
                queueBlock(static_cast<int>(localBranchTarget(index, *info, decode(opcode), count)), index);
            } else if (info->op == Op::OP_BSR) {
                const auto target = directTarget(index, decode(opcode).disp12);
                if (target >= 0 && target < count) {
                    flow.entries.insert(static_cast<int>(target));
                    queueBlock(static_cast<int>(target), index);
                }
            }
            switch (info->op) {
                case Op::OP_BRA:
                case Op::OP_RTS:
                case Op::OP_RTE:
                case Op::OP_JMP:
                case Op::OP_BRAF: break;
                default:
                    if (info->has_delay_slot || isConditionalBranch(*info)) queueBlock(next, index);
                    else pending.push_back(next);
                    break;
            }
        } catch (const std::runtime_error& error) {
            errors.emplace(index, error.what());
        }
    }
    return foundJoin;
}

using Constants = std::array<Candidates, kNumGpr>;

std::optional<std::uint32_t> literalAt(const std::vector<std::uint16_t>& words, std::uint32_t base,
                                       std::uint32_t address, unsigned width) {
    if (address < base || (address & (width - 1))) return std::nullopt;
    const auto offset = address - base;
    const auto index = offset / 2;
    if (index >= words.size()) return std::nullopt;
    if (width == 1) {
        const auto byte = words[index] >> (8 * (offset & 1u));
        return static_cast<std::uint32_t>(static_cast<std::int8_t>(byte));
    }
    if (width == 2) return static_cast<std::uint32_t>(static_cast<std::int16_t>(words[index]));
    if (index + 1 >= words.size()) return std::nullopt;
    return words[index] | (static_cast<std::uint32_t>(words[index + 1]) << 16);
}

void trackConstants(Constants& values, const InstrInfo& info, const Decoded& decoded,
                    const std::vector<std::uint16_t>& words, std::uint32_t base, std::uint32_t pc,
                    bool readonlyLiterals) {
    auto& dst = values[decoded.rn];
    const auto src = values[decoded.rm];
    const auto disp = decoded.op & 0xFFu;
    switch (info.op) {
        case Op::OP_MOV:
            dst = info.fmt == OperandFmt::imm_rn ? Candidates(decoded.imm8) : src;
            return;
        case Op::OP_MOVA:
            values[0] = (pc & ~3u) + 4 + 4 * disp;
            return;
        case Op::OP_ADD: {
            const auto operand = info.fmt == OperandFmt::imm_rn ? Candidates(decoded.imm8) : src;
            dst = info.fmt == OperandFmt::rm_rn && decoded.rn == decoded.rm
                ? dst.doubled() : dst.plus(operand);
            return;
        }
        case Op::OP_SUB:
            dst = decoded.rn == decoded.rm ? Candidates(0)
                : dst.plus(src.transform([](auto value) { return 0u - value; }));
            return;
        case Op::OP_NEG:
            dst = src.transform([](auto value) { return 0u - value; });
            return;
        case Op::OP_NOT:
            dst = src.transform([](auto value) { return ~value; });
            return;
        case Op::OP_SWAP_B:
            dst = src.transform([](auto value) {
                return (value & 0xffff0000u) | ((value & 0xffu) << 8) | ((value >> 8) & 0xffu);
            });
            return;
        case Op::OP_SWAP_W:
            dst = src.transform([](auto value) { return std::rotl(value, 16); });
            return;
        case Op::OP_XTRCT:
            if (decoded.rn == decoded.rm) {
                dst = src.transform([](auto value) { return std::rotl(value, 16); });
            } else {
                // Disjoint halves make addition equivalent to bitwise OR.
                dst = src.transform([](auto value) { return value << 16; })
                    .plus(dst.transform([](auto value) { return value >> 16; }));
            }
            return;
        case Op::OP_EXTU_B:
        case Op::OP_EXTU_W: {
            const auto mask = info.op == Op::OP_EXTU_B ? 0xffu : 0xffffu;
            dst = src.maskedBy(mask);
            return;
        }
        case Op::OP_EXTS_B:
            dst = src.transform([](auto value) {
                return static_cast<std::uint32_t>(static_cast<std::int8_t>(value));
            });
            return;
        case Op::OP_EXTS_W:
            dst = src.transform([](auto value) {
                return static_cast<std::uint32_t>(static_cast<std::int16_t>(value));
            });
            return;
        case Op::OP_ROTL:
            dst = dst.transform([](auto value) { return std::rotl(value, 1); });
            return;
        case Op::OP_ROTR:
            dst = dst.transform([](auto value) { return std::rotr(value, 1); });
            return;
        case Op::OP_AND:
            if (info.fmt == OperandFmt::imm_rn) {
                values[0] = values[0].maskedBy(disp);
            } else if (decoded.rn != decoded.rm) {
                dst = dst.intersectBits(src);
            }
            return;
        case Op::OP_OR:
        case Op::OP_XOR: {
            const bool exclusive = info.op == Op::OP_XOR;
            const auto combine = [exclusive](auto left, auto right) {
                return exclusive ? left ^ right : left | right;
            };
            if (info.fmt == OperandFmt::imm_rn) {
                values[0] = values[0].transform([&](auto value) { return combine(value, disp); });
            } else if (decoded.rn == decoded.rm) {
                if (exclusive) dst = Candidates(0);
            } else if (src.values().size() == 1) {
                dst = dst.transform([&](auto value) { return combine(value, src.values().front()); });
            } else if (dst.values().size() == 1) {
                const auto left = dst.values().front();
                dst = src.transform([&](auto value) { return combine(left, value); });
            } else {
                dst = {};
            }
            return;
        }
        case Op::OP_SHAL:
        case Op::OP_SHLL:
        case Op::OP_SHLL2:
        case Op::OP_SHLL8:
        case Op::OP_SHLL16: {
            const auto shift = (info.op == Op::OP_SHLL || info.op == Op::OP_SHAL) ? 1 : info.op == Op::OP_SHLL2 ? 2
                             : info.op == Op::OP_SHLL8 ? 8 : 16;
            dst = dst.transform([shift](auto value) { return value << shift; });
            return;
        }
        case Op::OP_SHLR:
        case Op::OP_SHLR2:
        case Op::OP_SHLR8:
        case Op::OP_SHLR16: {
            const auto shift = info.op == Op::OP_SHLR ? 1 : info.op == Op::OP_SHLR2 ? 2
                             : info.op == Op::OP_SHLR8 ? 8 : 16;
            dst = dst.transform([shift](auto value) { return value >> shift; });
            return;
        }
        case Op::OP_SHAR:
            dst = dst.transform([](auto value) { return (value >> 1) | (value & 0x80000000u); });
            return;
        case Op::OP_SHAD:
        case Op::OP_SHLD: {
            const bool arithmetic = info.op == Op::OP_SHAD;
            const auto shift = [arithmetic](std::uint32_t value, std::uint32_t count) {
                if ((count & 0x80000000u) == 0) return value << (count & 31u);
                const auto right = (~count & 31u) + 1u;
                if (!arithmetic) return right == 32 ? 0u : value >> right;
                return static_cast<std::uint32_t>(static_cast<std::int32_t>(value) >> (right == 32 ? 31 : right));
            };
            if (decoded.rn == decoded.rm) {
                dst = src.transform([&](auto value) { return shift(value, value); });
            } else if (src.values().size() == 1) {
                dst = dst.transform([&](auto value) { return shift(value, src.values().front()); });
            } else if (dst.values().size() == 1) {
                const auto value = dst.values().front();
                dst = src.transform([&](auto count) { return shift(value, count); });
            } else {
                dst = {};
            }
            return;
        }
        case Op::OP_NOP:
        case Op::OP_SETT:
        case Op::OP_CLRT: return;
        default: break;
    }
    const bool longword = info.op == Op::OP_MOV_L;
    const auto width = longword ? 4u : info.op == Op::OP_MOV_W ? 2u : 1u;
    const auto readFrom = [&](const Candidates& addresses) {
        Candidates result;
        if (!readonlyLiterals) return result;
        for (const auto address : addresses.values()) {
            const auto value = literalAt(words, base, address, width);
            if (!value) return Candidates{};
            result.insert(*value);
        }
        return result;
    };
    if (info.fmt == OperandFmt::movw_pc || info.fmt == OperandFmt::movl_pc) {
        const auto address = longword ? (pc & ~3u) + 4 + 4 * disp : pc + 4 + 2 * disp;
        dst = readFrom(address);
        return;
    }
    if (longword || info.op == Op::OP_MOV_W || info.op == Op::OP_MOV_B) {
        const auto displacement = width * (decoded.op & 0xFu);
        switch (info.fmt) {
            case OperandFmt::m2r_at_rm:
            case OperandFmt::m2r_at_rm_pos:
                dst = readFrom(src);
                if (info.fmt == OperandFmt::m2r_at_rm_pos && decoded.rn != decoded.rm)
                    values[decoded.rm] = src.plus(width);
                return;
            case OperandFmt::m2r_at_r0_rm:
                dst = readFrom(decoded.rm == 0 ? src.doubled() : src.plus(values[0]));
                return;
            case OperandFmt::m2r_at_disp_rm:
                dst = readFrom(src.plus(displacement));
                return;
            case OperandFmt::m2r_at_disp_rm_r0:
                values[0] = readFrom(src.plus(displacement));
                return;
            default: break;
        }
    }
    // A form whose effects are unmodeled may overwrite a register or change banks.
    values = {};
}

Flow discoverFlow(const std::vector<std::uint16_t>& words, const std::set<int>& entries, std::uint32_t base,
                  bool readonlyLiterals, bool reportFlow) {
    Flow flow{std::vector<bool>(words.size()), entries};
    std::vector<bool> blockStart(words.size());
    for (const int index : entries) blockStart[index] = true;
    std::vector<int> pending(entries.begin(), entries.end());
    std::map<int, int> retainedJoins;
    std::set<int> retriedJoins;
    std::map<int, std::string> errors;
    const auto restart = [&] {
        // Keep only the joins that triggered revalidation. Ordinary block
        // starts will be rediscovered from the graph rebuilt below.
        flow = Flow{std::vector<bool>(words.size()), entries};
        blockStart.assign(words.size(), false);
        for (const int index : entries) blockStart[index] = true;
        for (const auto& join : retainedJoins) blockStart[join.first] = true;
        pending.assign(entries.begin(), entries.end());
        errors.clear();
    };
    // A newly discovered indirect destination can expose another indirect transfer.
    for (;;) {
        if (discoverDirectFlow(words, flow, blockStart, pending, retainedJoins, errors)) {
            restart();
            continue;
        }
        bool foundJoin = false;
        Constants values{};
        flow.indirectSites.clear();
        for (std::size_t index = 0; flow.hasIndirectTransfer && index < words.size(); ++index) {
            if (!flow.reachable[index] || blockStart[index]) values = {};
            if (!flow.reachable[index]) continue;
            if (!errors.empty() && errors.contains(static_cast<int>(index))) {
                values = {};
                continue;
            }
            const auto& info = *lookup(words[index]);
            const auto decoded = decode(words[index]);
            const auto pc = base + 2u * static_cast<std::uint32_t>(index);
            if (!isIndirectTransfer(info.op)) {
                trackConstants(values, info, decoded, words, base, pc, readonlyLiterals);
                continue;
            }
            // The target is latched before the delay slot changes any registers.
            const auto operand = values[decoded.rn];
            values = {};
            const bool relative = info.op == Op::OP_BSRF || info.op == Op::OP_BRAF;
            const auto targets = relative ? operand.plus(pc + 4) : operand;
            if (reportFlow) flow.indirectSites.push_back({index, targets});
            for (const auto target : targets.values()) {
                const auto offset = target - base;
                if ((offset & 1u) || offset / 2 >= words.size()) continue;
                const int destination = static_cast<int>(offset / 2);
                if (!flow.reachable[destination]) {
                    pending.push_back(destination);
                } else if (!blockStart[destination]) {
                    blockStart[destination] = true;
                    retainedJoins.emplace(destination, static_cast<int>(index));
                    foundJoin = true;
                }
            }
        }
        // A join can invalidate a candidate seen earlier in this or a previous pass.
        if (foundJoin) {
            restart();
            continue;
        }
        if (!pending.empty()) {
            for (const int destination : pending) blockStart[destination] = true;
            continue;
        }

        // A discarded predecessor can leave a stale join. Try removing each
        // such join once. Keep it if its own removal rediscovers it.
        bool removedJoin = false;
        for (auto join = retainedJoins.begin(); join != retainedJoins.end(); ++join) {
            if (!flow.reachable[join->second] && retriedJoins.insert(join->first).second) {
                retainedJoins.erase(join);
                removedJoin = true;
                break;
            }
        }
        if (!removedJoin) break;
        restart();
    }
    // A later join can remove a speculative target with invalid instructions.
    // Diagnose only errors that remain reachable when discovery settles.
    if (!errors.empty()) {
        const auto& [index, error] = *errors.begin();
        throw std::runtime_error(error + " at instruction " + std::to_string(index));
    }
    return flow;
}

void writeFlowReport(std::ostream& out, const Flow& flow, const std::vector<std::uint16_t>& words,
                     std::uint32_t base) {
    out << "flow indirect=" << flow.indirectSites.size() << '\n';
    for (const auto& site : flow.indirectSites) {
        const auto pc = base + 2u * static_cast<std::uint32_t>(site.index);
        out << "flow 0x" << std::hex << pc << ' ' << lookup(words[site.index])->mnemonic;
        const auto targets = site.targets.values();
        if (targets.empty()) {
            out << " dynamic\n";
            continue;
        }
        if (targets.size() > 1) {
            out << " candidates";
            for (const auto target : targets) out << " 0x" << target;
            out << '\n';
            continue;
        }
        const auto target = targets.front();
        const auto offset = target - base;
        const auto kind = (offset & 1u) ? "unaligned" : offset / 2 >= words.size() ? "outside" : "local";
        out << ' ' << kind << " 0x" << target << '\n';
    }
    out << std::dec;
}

// Latch the target and PR before the delay slot. Transfers outside the discovered
// entries use the host's address table.
bool emitTransfer(std::ostream& source, const InstrInfo& info, uint16_t opcode, std::uint32_t pc,
                  const std::vector<uint16_t>& words, int index, const std::string& localBody,
                  const std::string& localEntry) {
    const auto decoded = decode(opcode);
    const auto reg = "r[" + std::to_string(decoded.rn) + "]";
    std::string target;
    bool call = false;
    switch (info.op) {
        case Op::OP_BSR:
            target = hex(pc + 4 + 2u * static_cast<std::uint32_t>(decoded.disp12));
            call = true;
            break;
        case Op::OP_BSRF: target = hex(pc + 4) + " + " + reg; call = true; break;
        case Op::OP_JSR: target = reg; call = true; break;
        case Op::OP_BRAF: target = hex(pc + 4) + " + " + reg; break;
        case Op::OP_JMP: target = reg; break;
        case Op::OP_RTS: target = "s.pr"; break;
        case Op::OP_RTE: target = "s.spc"; break;
        default: return false;
    }
    if (index + 1 == static_cast<int>(words.size())) throw std::runtime_error("missing delay slot");
    const auto ret = hex(pc + 4);
    source << "    {\n    const std::uint32_t target = " << target << ";\n";
    if (call) source << "    s.pr = " << ret << ";\n";
    // rte restores SR (banks, T) before its delay slot, as in the executor.
    if (info.op == Op::OP_RTE) source << "    s.set_sr(s.ssr);\n    t = s.t();\n";
    emitRegisterOperation(source, words[index + 1], pc + 2, true);
    source << "    s.set_t(t);\n";
    if (info.op == Op::OP_RTS || info.op == Op::OP_RTE) {
        source << "    s.pc = target;\n    return;\n    }\n";
        return true;
    }
    source << "    s.pc = target;\n";
    const auto targetIndex = directTarget(index, decoded.disp12);
    if (!localBody.empty() && info.op == Op::OP_BSR && targetIndex >= 0 &&
        targetIndex < static_cast<std::int64_t>(words.size())) {
        source << "    " << localBody << "(s, bus, " << targetIndex << ");\n";
    } else if (!localEntry.empty() && isIndirectTransfer(info.op)) {
        source << "    if (const int destination = " << localEntry << "(target); destination >= 0) {\n";
        if (call) {
            source << "        " << localBody << "(s, bus, destination);\n";
        } else {
            source << "        entry = destination;\n        goto dispatch_entry;\n";
        }
        source << "    } else {\n        hh::sh4::aot::dispatch(s, bus, target);\n    }\n";
    } else {
        source << "    hh::sh4::aot::dispatch(s, bus, target);\n";
    }
    if (!call) {
        // Tail jump: the callee's rts already set PC for our caller.
        source << "    return;\n    }\n";
        return true;
    }
    source << "    if (s.pc != " << ret << ") {\n"
           << "        hh::sh4::aot::return_mismatch(s, bus, " << ret << ");\n"
           << "        return;\n    }\n"
           << "    t = s.t();\n"
           << "    goto instruction_" << index + 2 << ";\n    }\n"; // skip the slot, already run
    return true;
}

bool parseHex(std::string_view value, auto& number) {
    const auto end = value.data() + value.size();
    const auto parsed = std::from_chars(value.data(), end, number, 16);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

struct IndirectTable {
    std::uint32_t address;
    std::uint32_t count;
    std::optional<std::uint32_t> relativeBase;
};

std::optional<IndirectTable> parseIndirectTable(std::string_view value, bool relative) {
    const auto separator = value.find(':');
    if (separator == std::string_view::npos) return std::nullopt;
    const auto baseSeparator = value.find(':', separator + 1);
    if ((baseSeparator != std::string_view::npos) != relative) return std::nullopt;
    IndirectTable table{};
    const auto alignmentMask = relative ? 1u : 3u;
    if (!parseHex(value.substr(0, separator), table.address) || (table.address & alignmentMask))
        return std::nullopt;
    const auto end = value.data() + (relative ? baseSeparator : value.size());
    const auto count = std::from_chars(value.data() + separator + 1, end, table.count);
    if (count.ec != std::errc{} || count.ptr != end || table.count == 0) return std::nullopt;
    if (relative) {
        std::uint32_t relativeBase{};
        if (!parseHex(value.substr(baseSeparator + 1), relativeBase)) return std::nullopt;
        table.relativeBase = relativeBase;
    }
    return table;
}

std::vector<std::uint16_t> readWords(const char* path, std::uint32_t base) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("cannot open input file");
    const auto size = static_cast<std::streamoff>(input.tellg());
    if (size <= 0 || (size & 1)) throw std::runtime_error("input file must contain whole 16-bit words");
    if (size > std::numeric_limits<std::uint32_t>::max() - base)
        throw std::runtime_error("input address range wraps");
    std::vector<unsigned char> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), size))
        throw std::runtime_error("cannot read complete input file");
    std::vector<std::uint16_t> words;
    words.reserve(bytes.size() / 2);
    for (std::size_t i = 0; i < bytes.size(); i += 2)
        words.push_back(static_cast<std::uint16_t>(bytes[i] | (bytes[i + 1] << 8)));
    return words;
}

} // namespace

int main(int argc, char** argv) {
    int first = 1;
    std::uint32_t base = 0;
    std::optional<std::uint32_t> entry;
    std::vector<std::uint32_t> indirectTargets;
    std::vector<IndirectTable> indirectTables;
    bool readonlyLiterals = false;
    bool reportFlow = false;
    bool standalone = false;
    const char* inputPath = nullptr;
    const char* outputPath = nullptr;
    std::string name = "run";
    while (argc > first && std::string_view(argv[first]).starts_with("--")) {
        const std::string_view option(argv[first]);
        if (option == "--readonly-literals") {
            readonlyLiterals = true;
            ++first;
            continue;
        }
        if (option == "--standalone") {
            standalone = true;
            ++first;
            continue;
        }
        if (option == "--report-flow") {
            reportFlow = true;
            ++first;
            continue;
        }
        if (argc == first + 1) {
            std::cerr << "missing value for " << option << '\n';
            return 1;
        }
        const std::string_view value(argv[first + 1]);
        if (option == "--output") {
            outputPath = argv[first + 1];
        } else if (option == "--name") {
            name = value;
        } else if (option == "--input") {
            inputPath = argv[first + 1];
        } else if (option == "--base") {
            if (!parseHex(value, base) || (base & 1u)) {
                std::cerr << "invalid base address\n";
                return 1;
            }
        } else if (option == "--entry") {
            std::uint32_t address{};
            if (!parseHex(value, address) || (address & 1u)) {
                std::cerr << "invalid entry address\n";
                return 1;
            }
            entry = address;
        } else if (option == "--indirect-target") {
            std::uint32_t address{};
            if (!parseHex(value, address) || (address & 1u)) {
                std::cerr << "invalid indirect target address\n";
                return 1;
            }
            indirectTargets.push_back(address);
        } else if (option == "--indirect-table" || option == "--indirect-table-rel16") {
            const bool relative = option == "--indirect-table-rel16";
            const auto table = parseIndirectTable(value, relative);
            if (!table) {
                std::cerr << "invalid indirect table; expected aligned HEX_ADDRESS:DECIMAL_COUNT"
                          << (relative ? ":HEX_BASE" : "") << '\n';
                return 1;
            }
            indirectTables.push_back(*table);
        } else {
            std::cerr << "unknown option " << option << '\n';
            return 1;
        }
        first += 2;
    }
    if (!inputPath && argc <= first) {
        std::cerr << "usage: ib-sh4-aot [--output FILE] [--base HEX_ADDRESS] [--entry HEX_ADDRESS] "
                     "[--indirect-target HEX_ADDRESS ...] [--indirect-table HEX_ADDRESS:DECIMAL_COUNT ...] "
                     "[--indirect-table-rel16 HEX_ADDRESS:DECIMAL_COUNT:HEX_BASE ...] "
                     "[--readonly-literals] [--report-flow] [--standalone] [--name FUNCTION] "
                     "{--input FILE | HEX_WORD [HEX_WORD ...]}\n";
        return 1;
    }
    if (inputPath && argc > first) {
        std::cerr << "cannot combine --input with hexadecimal instructions\n";
        return 1;
    }
    if (readonlyLiterals && !entry) {
        std::cerr << "--readonly-literals requires --entry\n";
        return 1;
    }
    if (reportFlow && !entry) {
        std::cerr << "--report-flow requires --entry\n";
        return 1;
    }
    if (!indirectTargets.empty() && !entry) {
        std::cerr << "--indirect-target requires --entry\n";
        return 1;
    }
    if (!indirectTables.empty() && !entry) {
        std::cerr << "--indirect-table or --indirect-table-rel16 requires --entry\n";
        return 1;
    }
    if (standalone && (!entry || name == "main")) {
        std::cerr << "--standalone requires --entry and a function name other than main\n";
        return 1;
    }

    std::vector<uint16_t> words;
    for (int index = first; index < argc; ++index) {
        const std::string_view word(argv[index]);
        uint16_t opcode{};
        if (!parseHex(word, opcode)) {
            std::cerr << "invalid hexadecimal instruction at argument " << index << '\n';
            return 1;
        }
        words.push_back(opcode);
    }
    std::optional<Flow> flow;
    int entryIndex = 0;
    try {
        std::error_code pathError;
        if (inputPath && outputPath && std::filesystem::equivalent(inputPath, outputPath, pathError))
            throw std::runtime_error("input and output refer to the same file");
        if (inputPath) words = readWords(inputPath, base);
        if (standalone && !hh::sh4::aot::standaloneImageFits(base, words.size()))
            throw std::runtime_error("standalone memory range wraps");
        if (entry) {
            if (*entry < base || (*entry - base) / 2 >= words.size())
                throw std::runtime_error("entry address outside input");
            if (words.size() > (std::numeric_limits<std::uint32_t>::max() - base) / 2)
                throw std::runtime_error("input address range wraps");
            entryIndex = static_cast<int>((*entry - base) / 2);
            std::set<int> entries{entryIndex};
            const auto addTarget = [&](std::uint32_t target) {
                if (target & 1u)
                    throw std::runtime_error("invalid indirect target address: " + hex(target));
                if (target < base || (target - base) / 2 >= words.size())
                    throw std::runtime_error("indirect target outside input: " + hex(target));
                entries.insert(static_cast<int>((target - base) / 2));
            };
            for (const auto target : indirectTargets) addTarget(target);
            const auto imageEnd = std::uint64_t{base} + 2ull * words.size();
            for (const auto& table : indirectTables) {
                const std::uint32_t width = table.relativeBase ? 2u : 4u;
                const auto tableEnd = std::uint64_t{table.address} + std::uint64_t{width} * table.count;
                if (table.address < base || tableEnd > imageEnd)
                    throw std::runtime_error("indirect table outside input: " + hex(table.address));
                for (std::uint32_t i = 0; i < table.count; ++i) {
                    // Alignment and the entire interval were checked before reading any entry.
                    const auto entryValue = literalAt(words, base, table.address + width * i, width).value();
                    // SH-4 ADD wraps at 32 bits. literalAt has already sign-extended a word.
                    addTarget(table.relativeBase.value_or(0) + entryValue);
                }
            }
            flow = discoverFlow(words, entries, base, readonlyLiterals, reportFlow);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }

    std::ostringstream source;
    source << "#include <cstdint>\n\n#include \"sh4/bus.hpp\"\n#include \"sh4/cpu.hpp\"\n"
              "#include \"sh4/mac.hpp\"\n#include \"sh4/aot_runtime.hpp\"\n#include \"sh4/fpu_ops.hpp\"\n\n";
    if (standalone) source << "#include \"sh4/aot_standalone.hpp\"\n\n";
    const auto localBody = flow ? name + "_body" : std::string{};
    const auto& body = flow ? localBody : name;
    const auto localEntry = flow && flow->hasIndirectTransfer ? name + "_entry" : std::string{};
    const int count = static_cast<int>(words.size());
    const auto endAddress = base + 2u * static_cast<std::uint32_t>(count);
    if (flow) source << "namespace {\n";
    if (!localEntry.empty()) {
        source << "int " << localEntry << "(std::uint32_t target) {\n"
               << "    const std::uint32_t offset = target - " << hex(base) << ";\n"
               << "    if (offset >= " << hex(endAddress - base) << " || (offset & 1u)) return -1;\n"
               << "    return static_cast<int>(offset / 2u);\n}\n\n";
    }
    source << "void " << body << "(hh::sh4::Sh4State& s, hh::sh4::Sh4Bus& bus";
    if (flow) source << ", int entry";
    source << ") {\n"
              "    auto& r = s.r;\n"
              "    bool t = s.t();\n";
    if (flow) {
        if (!localEntry.empty()) source << "dispatch_entry:;\n";
        source << "    switch (entry) {\n";
        for (int index = 0; index < count; ++index) {
            const bool canEnter = flow->hasIndirectTransfer ? flow->reachable[index] : flow->entries.contains(index);
            if (canEnter) source << "        case " << index << ": goto instruction_" << index << ";\n";
        }
        source << "        default:";
        if (!localEntry.empty()) source << " hh::sh4::aot::dispatch(s, bus, s.pc);";
        source << " return;\n    }\n";
    }
    for (int index = 0; index < count; ++index) {
        if (flow && !flow->reachable[index]) continue;
        try {
            source << "instruction_" << index << ":;\n";
            const auto opcode = words[index];
            const auto pc = base + 2u * static_cast<std::uint32_t>(index);
            const auto* info = lookup(opcode);
            if (info && emitTransfer(source, *info, opcode, pc, words, index, localBody, localEntry))
                continue;
            const bool unconditional = info && info->op == Op::OP_BRA;
            const bool conditional = info && isConditionalBranch(*info);
            if (!unconditional && !conditional) {
                emitRegisterOperation(source, opcode, pc, false);
                continue;
            }

            const auto target = localBranchTarget(index, *info, decode(opcode), count);

            const bool delayed = info->has_delay_slot;
            if (delayed && index + 1 == count) throw std::runtime_error("missing delay slot");
            const char* condition = info->op == Op::OP_BT || info->op == Op::OP_BT_S ? "t" : "!t";
            if (flow && conditional && delayed) {
                source << "    { const bool taken = " << condition << ";\n";
                emitRegisterOperation(source, words[index + 1], pc + 2, true);
                source << "    if (taken) goto instruction_" << target << ";\n"
                       << "    goto instruction_" << index + 2 << "; }\n";
                continue;
            }
            if (conditional) source << "    if (" << condition << ") {\n";
            // Evaluate the condition before executing a taken branch's slot.
            if (delayed) emitRegisterOperation(source, words[index + 1], pc + 2, true);
            source << "    goto instruction_" << target << ";\n";
            if (conditional) source << "    }\n";
        } catch (const std::runtime_error& error) {
            std::cerr << error.what() << " at instruction " << index << '\n';
            return 1;
        }
    }
    // Falling off the end leaves PC at the first address after the input.
    source << "instruction_" << count << ":;\n    s.pc = " << hex(endAddress) << ";\n"
           << "    s.set_t(t);\n}\n";
    if (flow) {
        source << "} // namespace\n\n"
               << "void " << name << "(hh::sh4::Sh4State& s, hh::sh4::Sh4Bus& bus) {\n"
               << "    " << body << "(s, bus, " << entryIndex << ");\n}\n";
    }
    if (standalone) {
        source << "\nint main() {\n    static constexpr std::uint16_t image[] = {";
        for (std::size_t i = 0; i < words.size(); ++i) {
            source << (i % 8 == 0 ? "\n        " : " ") << hex(words[i]) << ',';
        }
        source << "\n    };\n    return hh::sh4::aot::runStandalone(::" << name << ", image, "
               << hex(base) << ", " << hex(*entry) << ");\n}\n";
    }
    // Nothing is written when translation fails, so no partial code is emitted.
    if (!outputPath) {
        std::cout << source.str() << std::flush;
        if (!std::cout) {
            std::cerr << "cannot write generated source to stdout\n";
            return 1;
        }
    } else {
        std::ofstream output(outputPath, std::ios::binary);
        output << source.str();
        output.close();
        if (!output) {
            std::cerr << "cannot write " << outputPath << '\n';
            return 1;
        }
    }
    if (reportFlow) writeFlowReport(std::cerr, *flow, words, base);
}




#include "aot_emit.hpp"
#include "sh4/ops.hpp"
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace ib::codegen {
using namespace hh::sh4;
std::string hex(std::uint32_t value) {
    std::ostringstream text;
    text << "0x" << std::hex << value << "u";
    return text.str();
}

static std::string address(std::uint32_t value, bool mapped) {
    return mapped ? "(alias + " + hex(value) + ")" : hex(value);
}

// Loads sign-extend bytes and words to 32 bits, as the SH-4 does.
std::string load(unsigned unit, const std::string& address) {
    if (unit == 1)
        return "static_cast<std::uint32_t>(static_cast<std::int8_t>(bus.load8(" + address + ")))";
    if (unit == 2)
        return "static_cast<std::uint32_t>(static_cast<std::int16_t>(bus.load16(" + address + ")))";
    return "bus.load32(" + address + ")";
}

std::string store(unsigned unit, const std::string& address, const std::string& value) {
    if (unit == 1) return "bus.store8(" + address + ", static_cast<std::uint8_t>(" + value + "))";
    if (unit == 2) return "bus.store16(" + address + ", static_cast<std::uint16_t>(" + value + "))";
    return "bus.store32(" + address + ", " + value + ")";
}

// Returns false when the instruction does not access memory.
bool emitMemoryOperation(std::ostream& source, uint16_t opcode, std::uint32_t pc, bool mapped) {
    const auto* info = lookup(opcode);
    const auto decoded = decode(opcode);
    const auto n = std::to_string(decoded.rn);
    const auto m = std::to_string(decoded.rm);
    if (info->op == Op::OP_MOVA) {
        source << "    r[0] = " << address((pc & ~3u) + 4 + 4u * (opcode & 0xFF), mapped) << ";\n";
        return true;
    }

    unsigned unit = 0;
    switch (info->op) {
        case Op::OP_MOV_B: unit = 1; break;
        case Op::OP_MOV_W: unit = 2; break;
        case Op::OP_MOV_L: unit = 4; break;
        default: return false;
    }
    const auto disp = std::to_string(unit * (opcode & 0xFu));
    switch (info->fmt) {
        case OperandFmt::m2r_at_rm:
            source << "    r[" << n << "] = " << load(unit, "r[" + m + "]") << ";\n";
            break;
        case OperandFmt::m2r_at_rm_pos:
            source << "    r[" << n << "] = " << load(unit, "r[" + m + "]") << ";\n";
            if (decoded.rn != decoded.rm) source << "    r[" << m << "] += " << unit << "u;\n";
            break;
        case OperandFmt::m2r_at_r0_rm:
            source << "    r[" << n << "] = " << load(unit, "r[" + m + "] + r[0]") << ";\n";
            break;
        case OperandFmt::m2r_at_disp_rm:
            source << "    r[" << n << "] = " << load(unit, "r[" + m + "] + " + disp + "u") << ";\n";
            break;
        case OperandFmt::m2r_at_disp_rm_r0:
            source << "    r[0] = " << load(unit, "r[" + m + "] + " + disp + "u") << ";\n";
            break;
        case OperandFmt::movw_pc:
            source << "    r[" << n << "] = " << load(2, address(pc + 4 + 2u * (opcode & 0xFF), mapped)) << ";\n";
            break;
        case OperandFmt::movl_pc:
            source << "    r[" << n << "] = " << load(4, address((pc & ~3u) + 4 + 4u * (opcode & 0xFF), mapped)) << ";\n";
            break;
        case OperandFmt::r2m_at_rn:
            source << "    " << store(unit, "r[" + n + "]", "r[" + m + "]") << ";\n";
            break;
        case OperandFmt::r2m_at_rn_neg:
            // The value is read before the decrement, so Rm == Rn stores the old address.
            source << "    { const std::uint32_t a = r[" << n << "] - " << unit << "u; "
                   << store(unit, "a", "r[" + m + "]") << "; r[" << n << "] = a; }\n";
            break;
        case OperandFmt::r2m_r0_rn:
            source << "    " << store(unit, "r[" + n + "] + r[0]", "r[" + m + "]") << ";\n";
            break;
        case OperandFmt::r2m_disp_rn:
            source << "    " << store(unit, "r[" + n + "] + " + disp + "u", "r[" + m + "]") << ";\n";
            break;
        case OperandFmt::r2m_disp_rn_r0:
            source << "    " << store(unit, "r[" + m + "] + " + disp + "u", "r[0]") << ";\n";
            break;
        case OperandFmt::m2r_at_disp_gbr: // GBR forms use the whole byte as displacement
            source << "    r[0] = " << load(unit, "s.gbr + " + std::to_string(unit * (opcode & 0xFFu)) + "u") << ";\n";
            break;
        case OperandFmt::r2m_disp_gbr:
            source << "    " << store(unit, "s.gbr + " + std::to_string(unit * (opcode & 0xFFu)) + "u", "r[0]") << ";\n";
            break;
        default:
            throw std::runtime_error("unsupported memory addressing mode");
    }
    return true;
}

// Name of the system register selected by lds/sts (bits 6-4), or nullptr.
const char* systemRegister(uint16_t opcode) {
    switch ((opcode >> 4) & 0xF) {
        case 0: return "mach";
        case 1: return "macl";
        case 2: return "pr";
        case 5: return "fpul";
        case 6: return "fpscr";
        default: return nullptr;
    }
}

std::string assignSystemRegister(const char* name, const std::string& value) {
    // FPSCR writes go through set_fpscr, which masks reserved bits and swaps banks on FR.
    if (std::string_view(name) == "fpscr") return "s.set_fpscr(" + value + ")";
    return std::string("s.") + name + " = " + value;
}

// Returns false when the instruction is neither FPU nor a system register move.
bool emitFpuOperation(std::ostream& source, uint16_t opcode) {
    const auto* info = lookup(opcode);
    const auto decoded = decode(opcode);
    const auto n = std::to_string(decoded.rn);
    const auto m = std::to_string(decoded.rm);
    const std::string fpu = "hh::sh4::fpu::";
    const char* unary = nullptr;
    const char* binary = nullptr;
    const char* arith = nullptr;
    switch (info->op) {
        case Op::OP_FABS: unary = "abs"; break;
        case Op::OP_FNEG: unary = "neg"; break;
        case Op::OP_FSQRT: unary = "sqrt"; break;
        case Op::OP_FSRRA: unary = "srra"; break;
        case Op::OP_FLDI0: unary = "ldi0"; break;
        case Op::OP_FLDI1: unary = "ldi1"; break;
        case Op::OP_FLDS: unary = "lds"; break;
        case Op::OP_FSTS: unary = "sts"; break;
        case Op::OP_FLOAT: unary = "float_from_fpul"; break;
        case Op::OP_FTRC: unary = "trc"; break;
        case Op::OP_FCNVSD: unary = "cnvsd"; break;
        case Op::OP_FCNVDS: unary = "cnvds"; break;
        case Op::OP_FSCA: unary = "sca"; break;
        case Op::OP_FIPR: unary = "ipr"; break;
        case Op::OP_FTRV: unary = "trv"; break;
        case Op::OP_FMAC: binary = "mac"; break;
        case Op::OP_FADD: arith = "add"; break;
        case Op::OP_FSUB: arith = "sub"; break;
        case Op::OP_FMUL: arith = "mul"; break;
        case Op::OP_FDIV: arith = "div"; break;
        case Op::OP_FCMP_EQ:
            source << "    t = " << fpu << "cmp_eq(s, " << n << ", " << m << ");\n";
            return true;
        case Op::OP_FCMP_GT:
            source << "    t = " << fpu << "cmp_gt(s, " << n << ", " << m << ");\n";
            return true;
        case Op::OP_FRCHG: source << "    " << fpu << "rchg(s);\n"; return true;
        case Op::OP_FSCHG: source << "    " << fpu << "schg(s);\n"; return true;
        case Op::OP_FMOV:
        case Op::OP_FMOV_S: {
            const char* form = nullptr;
            switch (info->fmt) {
                case OperandFmt::fp_fmov_dr: form = "mov_rr"; break;
                case OperandFmt::fp_fmov_dr_r2m_idx: form = "mov_store_idx"; break;
                case OperandFmt::fp_fmov_s_m2r: form = "mov_load"; break;
                case OperandFmt::fp_fmov_s_m2r_pos: form = "mov_load_post"; break;
                case OperandFmt::fp_fmov_s_m2r_idx: form = "mov_load_idx"; break;
                case OperandFmt::fp_fmov_s_r2m: form = "mov_store"; break;
                case OperandFmt::fp_fmov_s_r2m_neg: form = "mov_store_pre"; break;
                default: throw std::runtime_error("unsupported fmov form");
            }
            const bool memory = info->fmt != OperandFmt::fp_fmov_dr;
            source << "    " << fpu << form << "(s, " << (memory ? "bus, " : "") << n << ", " << m << ");\n";
            return true;
        }
        case Op::OP_LDS:
        case Op::OP_STS:
        case Op::OP_LDS_L:
        case Op::OP_STS_L: {
            const char* name = systemRegister(opcode);
            if (!name) throw std::runtime_error("unsupported system register");
            const auto reg = "r[" + n + "]";
            if (info->op == Op::OP_LDS) source << "    " << assignSystemRegister(name, reg) << ";\n";
            else if (info->op == Op::OP_STS) source << "    " << reg << " = s." << name << ";\n";
            else if (info->op == Op::OP_LDS_L)
                source << "    { const std::uint32_t v = bus.load32(" << reg << "); " << reg << " += 4; "
                       << assignSystemRegister(name, "v") << "; }\n";
            else
                source << "    { const std::uint32_t v = s." << name << "; " << reg << " -= 4; bus.store32("
                       << reg << ", v); }\n";
            return true;
        }
        default: return false;
    }
    if (unary) source << "    " << fpu << unary << "(s, " << n << ");\n";
    else if (binary) source << "    " << fpu << binary << "(s, " << n << ", " << m << ");\n";
    else source << "    " << fpu << "arith(s, " << fpu << "Arith::" << arith << ", " << n << ", " << m << ");\n";
    return true;
}

// Control register selected by ldc/stc (bits 7-4), as in the executor's creg_of.
std::string controlRegister(uint16_t opcode, unsigned expectedLowNibble) {
    switch (opcode & 0xF0FFu) {
        case 0x003A:
        case 0x4032: return "s.sgr";
        case 0x00FA:
        case 0x40F2:
        case 0x40FA:
        case 0x40F6: return "s.dbr";
        default: break;
    }
    if ((opcode & 0xF) != expectedLowNibble) return {};
    const unsigned field = (opcode >> 4) & 0xF;
    if (field & 8) return "s.rbank[" + std::to_string(field & 7) + "]";
    switch (field) {
        case 0: return "sr";
        case 1: return "s.gbr";
        case 2: return "s.vbr";
        case 3: return "s.ssr";
        case 4: return "s.spc";
        default: return "";
    }
}

// Integer ALU, GBR addressing and control registers; semantics mirror the step
// executor (src/cpu.cpp). Returns false for anything else.
bool emitIntegerOperation(std::ostream& source, const InstrInfo& info, uint16_t opcode, std::uint32_t pc, bool mapped) {
    const auto decoded = decode(opcode);
    const auto n = "r[" + std::to_string(decoded.rn) + "]";
    const auto m = "r[" + std::to_string(decoded.rm) + "]";
    const auto uimm = hex(opcode & 0xFFu);
    const auto line = [&](const std::string& text) { source << "    " << text << "\n"; };
    const auto hook = [&](const std::string& name, const std::string& args) {
        line("if (s." + name + ") { s.pc = " + address(pc, mapped) + "; s.set_t(t); s." + name + "(s" + args + "); t = s.t(); }");
    };
    const bool immediate = info.fmt == OperandFmt::imm_rn;
    switch (info.op) {
        case Op::OP_ADDC:
            line("{ const std::uint32_t a = " + n + ", x = a + " + m + ", v = x + std::uint32_t(t); t = a > x || x > v; " +
                 n + " = v; }");
            return true;
        case Op::OP_ADDV:
            line("{ const std::uint32_t a = " + n + ", b = " + m + ", v = a + b; t = ((~(a ^ b) & (a ^ v)) >> 31) != 0; " +
                 n + " = v; }");
            return true;
        case Op::OP_SUBC:
            line("{ const std::uint32_t a = " + n + ", x = a - " + m + ", v = x - std::uint32_t(t); t = a < x || x < v; " +
                 n + " = v; }");
            return true;
        case Op::OP_SUBV:
            line("{ const std::uint32_t a = " + n + ", b = " + m + ", v = a - b; t = (((a ^ b) & (a ^ v)) >> 31) != 0; " +
                 n + " = v; }");
            return true;
        case Op::OP_NEG: line(n + " = 0u - " + m + ";"); return true;
        case Op::OP_NEGC:
            line("{ const std::uint32_t x = 0u - " + m + ", v = x - std::uint32_t(t); t = 0u < x || x < v; " + n + " = v; }");
            return true;
        case Op::OP_MAC_L:
        case Op::OP_MAC_W: {
            const bool wide = info.op == Op::OP_MAC_L;
            line(std::string("hh::sh4::") + (wide ? "macLong" : "macWord") + "(s, bus, " +
                 std::to_string(decoded.rn) + ", " + std::to_string(decoded.rm) + ");");
            return true;
        }
        case Op::OP_MUL_L: line("s.macl = " + n + " * " + m + ";"); return true;
        case Op::OP_MULS_W:
            line("s.macl = std::uint32_t(std::int32_t(std::int16_t(" + n + " & 0xFFFF)) * std::int32_t(std::int16_t(" + m +
                 " & 0xFFFF)));");
            return true;
        case Op::OP_MULU_W:
            line("s.macl = std::uint32_t(std::uint16_t(" + n + " & 0xFFFF)) * std::uint32_t(std::uint16_t(" + m +
                 " & 0xFFFF));");
            return true;
        case Op::OP_DMULS_L:
            line("{ const std::int64_t v = std::int64_t(std::int32_t(" + n + ")) * std::int64_t(std::int32_t(" + m +
                 ")); s.mach = std::uint32_t(std::uint64_t(v) >> 32); s.macl = std::uint32_t(v); }");
            return true;
        case Op::OP_DMULU_L:
            line("{ const std::uint64_t v = std::uint64_t(" + n + ") * std::uint64_t(" + m +
                 "); s.mach = std::uint32_t(v >> 32); s.macl = std::uint32_t(v); }");
            return true;
        case Op::OP_DIV0S:
            line("{ const bool q = (" + n + " >> 31) != 0, mb = (" + m +
                 " >> 31) != 0; s.set_sr_bit(hh::sh4::kSrQ, q); s.set_sr_bit(hh::sh4::kSrM, mb); t = q != mb; }");
            return true;
        case Op::OP_DIV0U:
            line("s.set_sr_bit(hh::sh4::kSrQ, false); s.set_sr_bit(hh::sh4::kSrM, false); t = false;");
            return true;
        case Op::OP_DIV1:
            line("{");
            line("    const bool oldQ = (s.sr & hh::sh4::kSrQ) != 0, mb = (s.sr & hh::sh4::kSrM) != 0;");
            line("    bool q = (" + n + " & 0x80000000u) != 0;");
            line("    const std::uint32_t divisor = " + m + ";");
            line("    std::uint32_t v = (" + n + " << 1) | std::uint32_t(t);");
            line("    const std::uint32_t before = v;");
            line("    if (oldQ == mb) { v -= divisor; const bool c = v > before; q = oldQ ? (q ? c : !c) : (q ? !c : c); }");
            line("    else { v += divisor; const bool c = v < before; q = oldQ ? (q ? !c : c) : (q ? c : !c); }");
            line("    s.set_sr_bit(hh::sh4::kSrQ, q); t = q == mb; " + n + " = v;");
            line("}");
            return true;
        case Op::OP_SWAP_B:
            line("{ const std::uint32_t v = " + m + "; " + n +
                 " = (v & 0xFFFF0000u) | ((v & 0xFFu) << 8) | ((v >> 8) & 0xFFu); }");
            return true;
        case Op::OP_SWAP_W: line("{ const std::uint32_t v = " + m + "; " + n + " = (v << 16) | (v >> 16); }"); return true;
        case Op::OP_XTRCT: line(n + " = (" + m + " << 16) | (" + n + " >> 16);"); return true;
        case Op::OP_CMP_EQ:
            if (!immediate) return false; // register form is handled by the caller
            line("t = r[0] == static_cast<std::uint32_t>(" + std::to_string(decoded.imm8) + ");");
            return true;
        case Op::OP_CMP_HS: line("t = " + n + " >= " + m + ";"); return true;
        case Op::OP_CMP_GE: line("t = std::int32_t(" + n + ") >= std::int32_t(" + m + ");"); return true;
        case Op::OP_CMP_HI: line("t = " + n + " > " + m + ";"); return true;
        case Op::OP_CMP_GT: line("t = std::int32_t(" + n + ") > std::int32_t(" + m + ");"); return true;
        case Op::OP_CMP_PZ: line("t = std::int32_t(" + n + ") >= 0;"); return true;
        case Op::OP_CMP_PL: line("t = std::int32_t(" + n + ") > 0;"); return true;
        case Op::OP_CMP_STR:
            line("{ const std::uint32_t x = " + n + " ^ " + m +
                 "; t = !(x & 0xFF000000u) || !(x & 0x00FF0000u) || !(x & 0x0000FF00u) || !(x & 0x000000FFu); }");
            return true;
        // Logic immediates are zero-extended (SLEIGH U_0).
        case Op::OP_TST:
            line(immediate ? "t = (r[0] & " + uimm + ") == 0;" : "t = (" + n + " & " + m + ") == 0;");
            return true;
        case Op::OP_AND:
            if (!immediate) return false;
            line("r[0] &= " + uimm + ";");
            return true;
        case Op::OP_OR:
            if (!immediate) return false;
            line("r[0] |= " + uimm + ";");
            return true;
        case Op::OP_XOR:
            if (!immediate) return false;
            line("r[0] ^= " + uimm + ";");
            return true;
        case Op::OP_NOT: line(n + " = ~" + m + ";"); return true;
        case Op::OP_EXTU_B: line(n + " = " + m + " & 0xFFu;"); return true;
        case Op::OP_EXTU_W: line(n + " = " + m + " & 0xFFFFu;"); return true;
        case Op::OP_EXTS_B:
            line(n + " = static_cast<std::uint32_t>(static_cast<std::int8_t>(" + m + " & 0xFFu));");
            return true;
        case Op::OP_EXTS_W:
            line(n + " = static_cast<std::uint32_t>(static_cast<std::int16_t>(" + m + " & 0xFFFFu));");
            return true;
        case Op::OP_SHAL: line("t = (" + n + " >> 31) != 0; " + n + " <<= 1;"); return true;
        case Op::OP_SHAR:
            line("t = (" + n + " & 1u) != 0; " + n + " = std::uint32_t(std::int32_t(" + n + ") >> 1);");
            return true;
        case Op::OP_SHAD:
            line("{ const std::int32_t k = std::int32_t(" + m + "); if (k >= 0) " + n + " <<= (k & 31); else { const int k2 = (~k & 31) + 1; " +
                 n + " = std::uint32_t(std::int32_t(" + n + ") >> (k2 >= 32 ? 31 : k2)); } }");
            return true;
        case Op::OP_SHLD:
            line("{ const std::int32_t k = std::int32_t(" + m + "); if (k >= 0) " + n + " <<= (k & 31); else { const int k2 = (~k & 31) + 1; " +
                 n + " = k2 >= 32 ? 0u : " + n + " >> k2; } }");
            return true;
        case Op::OP_ROTL:
            line("{ const std::uint32_t v = " + n + "; " + n + " = (v << 1) | (v >> 31); t = (v >> 31) != 0; }");
            return true;
        case Op::OP_ROTR:
            line("{ const std::uint32_t v = " + n + "; " + n + " = (v >> 1) | (v << 31); t = (v & 1u) != 0; }");
            return true;
        case Op::OP_ROTCL:
            line("{ const std::uint32_t v = " + n + "; " + n + " = (v << 1) | std::uint32_t(t); t = (v >> 31) != 0; }");
            return true;
        case Op::OP_ROTCR:
            line("{ const std::uint32_t v = " + n + "; " + n + " = (v >> 1) | (std::uint32_t(t) << 31); t = (v & 1u) != 0; }");
            return true;
        // Host hooks observe the current instruction address and all status bits.
        case Op::OP_OCBI:
        case Op::OP_OCBP:
        case Op::OP_OCBWB:
        case Op::OP_PREF:
            hook("on_cache", ", " + n + ", " + hex(opcode));
            return true;
        case Op::OP_TRAPA:
            hook("on_trapa", ", " + uimm);
            return true;
        case Op::OP_SLEEP: hook("on_sleep", ""); return true;
        case Op::OP_LDTLB: hook("on_ldtlb", ""); return true;
        case Op::OP_TAS_B:
            line("{ const std::uint32_t a = " + n + "; const std::uint8_t v = bus.load8(a); t = v == 0; "
                 "bus.store8(a, static_cast<std::uint8_t>(v | 0x80u)); }");
            return true;
        case Op::OP_MOVCA_L: line("bus.store32(" + n + ", r[0]);"); return true;
        case Op::OP_CLRMAC: line("s.mach = 0; s.macl = 0;"); return true;
        case Op::OP_CLRS: line("s.set_sr_bit(hh::sh4::kSrS, false);"); return true;
        case Op::OP_SETS: line("s.set_sr_bit(hh::sh4::kSrS, true);"); return true;
        case Op::OP_AND_B:
        case Op::OP_OR_B:
        case Op::OP_XOR_B:
        case Op::OP_TST_B: {
            const std::string head = "{ const std::uint32_t a = s.gbr + r[0]; const std::uint8_t v = bus.load8(a); ";
            if (info.op == Op::OP_TST_B) line(head + "t = (v & " + uimm + ") == 0; }");
            else {
                const char* operation = info.op == Op::OP_AND_B ? " & " : info.op == Op::OP_OR_B ? " | " : " ^ ";
                line(head + "bus.store8(a, static_cast<std::uint8_t>(v" + operation + uimm + ")); }");
            }
            return true;
        }
        case Op::OP_STC:
        case Op::OP_LDC:
        case Op::OP_STC_L:
        case Op::OP_LDC_L: {
            // stc/ldc keep the register in bits 11-8; bits 7-4 pick the control register.
            const unsigned expected = info.op == Op::OP_STC ? 0x2 : info.op == Op::OP_STC_L ? 0x3
                                      : info.op == Op::OP_LDC ? 0xE : 0x7;
            const auto reg = controlRegister(opcode, expected);
            if (reg.empty()) throw std::runtime_error("unsupported control register");
            const bool isSr = reg == "sr";
            if (info.op == Op::OP_STC || info.op == Op::OP_STC_L) {
                const auto value = isSr ? std::string("(s.set_t(t), s.sr)") : reg;
                if (info.op == Op::OP_STC) line(n + " = " + value + ";");
                else line("{ const std::uint32_t v = " + value + "; " + n + " -= 4; bus.store32(" + n + ", v); }");
            } else {
                const auto value = info.op == Op::OP_LDC ? n : std::string("v");
                const auto assign = isSr ? "s.set_sr(" + value + "); t = s.t();" : reg + " = " + value + ";";
                if (info.op == Op::OP_LDC) line(assign);
                else line("{ const std::uint32_t v = bus.load32(" + n + "); " + n + " += 4; " + assign + " }");
            }
            return true;
        }
        default: return false;
    }
}

namespace {
void emitOperation(std::ostream& source, uint16_t opcode, std::uint32_t pc, bool delaySlot, bool mapped);
}

// IB15: each instruction of the image that reaches the bus is marked with IB_SITE(address).
// The macro is empty in the game; a probe build records the exact instruction of each
// device access with it.
namespace {
std::map<std::uint32_t, std::uint32_t> nativeSites;

// The single bus access of a listed instruction becomes the service call with its id.
std::string toService(const std::string& text, std::uint32_t id, std::uint32_t pc) {
    static const std::pair<const char*, const char*> calls[] = {
        {"bus.load8(", "1, "}, {"bus.load16(", "2, "}, {"bus.load32(", "4, "},
        {"bus.store8(", "1, "}, {"bus.store16(", "2, "}, {"bus.store32(", "4, "}};
    std::string out = text;
    unsigned found = 0;
    for (const auto& [call, width] : calls) {
        for (size_t at = out.find(call); at != std::string::npos; at = out.find(call, at + 1)) {
            const bool read = std::string(call).find("load") != std::string::npos;
            out.replace(at, std::string(call).size(),
                        std::string(read ? "bus.serviceRead(" : "bus.serviceWrite(") + std::to_string(id) + "u, " + width);
            ++found;
        }
    }
    if (found != 1) throw std::runtime_error("native site at image offset " + hex(pc) + " has " + std::to_string(found) +
                                             " bus accesses (expected one)");
    return out;
}
}

void setNativeSites(const std::map<std::uint32_t, std::uint32_t>& sites) { nativeSites = sites; }

void emitRegisterOperation(std::ostream& source, uint16_t opcode, std::uint32_t pc, bool delaySlot, bool mapped) {
    if (!mapped) { emitOperation(source, opcode, pc, delaySlot, mapped); return; }
    std::ostringstream body;
    emitOperation(body, opcode, pc, delaySlot, mapped);
    std::string text = body.str();
    if (const auto site = nativeSites.find(pc); site != nativeSites.end()) text = toService(text, site->second, pc);
    if (text.find("bus.") != std::string::npos) source << "    IB_SITE(alias + " << hex(pc) << ");\n";
    source << text;
}

namespace {
void emitOperation(std::ostream& source, uint16_t opcode, std::uint32_t pc, bool delaySlot, bool mapped) {
    const auto* info = lookup(opcode);
    const auto decoded = decode(opcode);
    const auto group = opcode >> 12;
    if (!info) throw std::runtime_error("illegal instruction");
    if (delaySlot && illegalInDelaySlot(*info, opcode))
        throw std::runtime_error("instruction is illegal in a delay slot");
    if (info->op == Op::OP_NOP) return;
    if (emitMemoryOperation(source, opcode, pc, mapped)) return;
    if (emitFpuOperation(source, opcode)) return;

    if (group == 0xE || group == 0x7) {
        source << "    r[" << decoded.rn << "] "
               << (group == 0xE ? "=" : "+=")
               << " static_cast<std::uint32_t>(" << decoded.imm8 << ");\n";
        return;
    }

    if (opcode == 0x0008 || opcode == 0x0018) {
        source << "    t = " << (opcode == 0x0018 ? "true" : "false") << ";\n";
        return;
    }
    if ((opcode & 0xF00F) == 0x3000) {
        source << "    t = r[" << decoded.rn << "] == r[" << decoded.rm << "];\n";
        return;
    }

    if (info->op == Op::OP_DT) {
        source << "    t = --r[" << decoded.rn << "] == 0;\n";
        return;
    }
    if (info->op == Op::OP_MOVT) {
        source << "    r[" << decoded.rn << "] = static_cast<std::uint32_t>(t);\n";
        return;
    }
    unsigned shift = 0;
    bool right = false;
    switch (info->op) {
        case Op::OP_SHLL:   shift = 1; break;
        case Op::OP_SHLR:   shift = 1; right = true; break;
        case Op::OP_SHLL2:  shift = 2; break;
        case Op::OP_SHLR2:  shift = 2; right = true; break;
        case Op::OP_SHLL8:  shift = 8; break;
        case Op::OP_SHLR8:  shift = 8; right = true; break;
        case Op::OP_SHLL16: shift = 16; break;
        case Op::OP_SHLR16: shift = 16; right = true; break;
        default: break;
    }
    if (shift) {
        if (shift == 1) {
            source << "    t = (r[" << decoded.rn << "] & "
                   << (right ? "1u" : "0x80000000u") << ") != 0;\n";
        }
        source << "    r[" << decoded.rn << "] " << (right ? ">>=" : "<<=")
               << ' ' << shift << ";\n";
        return;
    }
    if (emitIntegerOperation(source, *info, opcode, pc, mapped)) return;
    const char* operation = nullptr;
    switch (opcode & 0xF00F) {
        case 0x6003: operation = "="; break;
        case 0x300C: operation = "+="; break;
        case 0x3008: operation = "-="; break;
        case 0x2009: operation = "&="; break;
        case 0x200A: operation = "^="; break;
        case 0x200B: operation = "|="; break;
        default: throw std::runtime_error("unsupported instruction");
    }
    source << "    r[" << decoded.rn << "] " << operation
           << " r[" << decoded.rm << "];\n";
}

} // namespace

} // namespace ib::codegen

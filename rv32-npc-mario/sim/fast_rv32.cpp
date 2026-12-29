#include "fast_rv32.h"
#include "board.h"

namespace {
template <unsigned Bits>
uint32_t sign_extend(uint32_t input) {
    constexpr uint32_t sign = uint32_t{1} << (Bits - 1);
    return (input ^ sign) - sign;
}

uint32_t divide(uint32_t a, uint32_t b, bool signed_operands, bool remainder) {
    if (b == 0) return remainder ? a : 0xffffffffu;
    if (!signed_operands) return remainder ? a % b : a / b;
    if (a == 0x80000000u && b == 0xffffffffu) return remainder ? 0 : a;
    const auto lhs = static_cast<int32_t>(a);
    const auto rhs = static_cast<int32_t>(b);
    return static_cast<uint32_t>(remainder ? lhs % rhs : lhs / rhs);
}
}

FastRv32::FastRv32(uint32_t start_pc, const std::array<uint32_t, 32> &registers)
    : pc(start_pc), registers_(registers), cache_(CacheEntries) {
    registers_[0] = 0;
}

FastRv32::Decoded FastRv32::decode(uint32_t raw) {
    static constexpr Op arithmetic[] = {
        Op::Add, Op::ShiftLeft, Op::LessSigned, Op::LessUnsigned,
        Op::Xor, Op::ShiftRight, Op::Or, Op::And
    };
    static constexpr Op multiply[] = {
        Op::Mul, Op::MulHigh, Op::MulHighMixed, Op::MulHighUnsigned,
        Op::Div, Op::DivUnsigned, Op::Rem, Op::RemUnsigned
    };
    static constexpr Op branches[] = {
        Op::Beq, Op::Bne, Op::Illegal, Op::Illegal, Op::Blt, Op::Bge, Op::Bltu, Op::Bgeu
    };

    Decoded result;
    result.instruction = raw;
    const auto opcode = raw & 0x7f;
    const auto fun3 = (raw >> 12) & 7;
    const auto fun7 = raw >> 25;
    result.rd = (raw >> 7) & 31;
    result.rs1 = (raw >> 15) & 31;
    result.rs2 = (raw >> 20) & 31;
    result.imm = sign_extend<12>(raw >> 20);
    result.variant = static_cast<uint8_t>(fun3);

    switch (opcode) {
        case 0x13: // Integer register-immediate instructions.
            result.rhs_immediate = true;
            if (fun3 == 5 && fun7 == 0x20) result.op = Op::ShiftArithmetic;
            else if ((fun3 != 1 && fun3 != 5) || fun7 == 0) result.op = arithmetic[fun3];
            break;
        case 0x33:
            if (fun7 == 0) result.op = arithmetic[fun3];
            else if (fun7 == 1) result.op = multiply[fun3];
            else if (fun7 == 0x20 && fun3 == 0) result.op = Op::Sub;
            else if (fun7 == 0x20 && fun3 == 5) result.op = Op::ShiftArithmetic;
            break;
        case 0x37: case 0x17:
            result.op = opcode == 0x37 ? Op::Lui : Op::Auipc;
            result.imm = raw & 0xfffff000u;
            break;
        case 0x6f:
            result.op = Op::Jal;
            result.imm = sign_extend<21>(((raw >> 31) << 20) | (raw & 0xff000) |
                         (((raw >> 20) & 1) << 11) | ((raw >> 20) & 0x7fe));
            break;
        case 0x67:
            if (fun3 == 0) result.op = Op::Jalr;
            break;
        case 0x63:
            result.op = branches[fun3];
            result.imm = sign_extend<13>(((raw >> 31) << 12) | (((raw >> 7) & 1) << 11) |
                         ((raw >> 20) & 0x7e0) | ((raw >> 7) & 0x1e));
            result.rd = 0;
            break;
        case 0x03:
            if (fun3 <= 2 || fun3 == 4 || fun3 == 5) result.op = Op::Load;
            break;
        case 0x23:
            if (fun3 <= 2) result.op = Op::Store;
            result.imm = sign_extend<12>((fun7 << 5) | result.rd);
            result.rd = 0;
            break;
        case 0x0f:
            if (fun3 == 0) result.op = Op::Fence;
            result.rd = 0;
            break;
        case 0x73:
            if (raw == 0x00100073u) result.op = Op::Break;
            else if (raw == 0x00000073u) result.op = Op::Call;
            break;
        default: break;
    }
    return result;
}

bool FastRv32::trap(unsigned cause) {
    stop_cause = cause;
    halted = true;
    return false;
}

bool FastRv32::step(Board &board, uint64_t cycle) {
    const auto fetched = board.fetch(pc);
    instruction = fetched.word;
    if ((pc & 3) != 0) return trap(0);
    if (fetched.fault) return trap(1);

    auto &insn = cache_[(pc >> 2) & (CacheEntries - 1)];
    // Retain the instruction word as a tag so writes to code are visible.
    if (insn.instruction != instruction) insn = decode(instruction);
    const uint32_t a = registers_[insn.rs1];
    const uint32_t b = insn.rhs_immediate ? insn.imm : registers_[insn.rs2];
    const uint32_t sequential_pc = pc + 4;
    uint32_t next_pc = sequential_pc;
    uint32_t value = 0;

    switch (insn.op) {
        case Op::Add: value = a + b; break;
        case Op::Sub: value = a - b; break;
        case Op::ShiftLeft: value = a << (b & 31); break;
        case Op::LessSigned: value = static_cast<int32_t>(a) < static_cast<int32_t>(b); break;
        case Op::LessUnsigned: value = a < b; break;
        case Op::Xor: value = a ^ b; break;
        case Op::ShiftRight: value = a >> (b & 31); break;
        case Op::ShiftArithmetic: value = static_cast<uint32_t>(static_cast<int32_t>(a) >> (b & 31)); break;
        case Op::Or: value = a | b; break;
        case Op::And: value = a & b; break;
        case Op::Mul: value = a * b; break;
        case Op::MulHigh:
            value = static_cast<uint64_t>(int64_t{static_cast<int32_t>(a)} * static_cast<int32_t>(b)) >> 32;
            break;
        case Op::MulHighMixed:
            value = static_cast<uint64_t>(int64_t{static_cast<int32_t>(a)} * int64_t{b}) >> 32;
            break;
        case Op::MulHighUnsigned: value = (uint64_t{a} * b) >> 32; break;
        case Op::Div: value = divide(a, b, true, false); break;
        case Op::DivUnsigned: value = divide(a, b, false, false); break;
        case Op::Rem: value = divide(a, b, true, true); break;
        case Op::RemUnsigned: value = divide(a, b, false, true); break;
        case Op::Lui: value = insn.imm; break;
        case Op::Auipc: value = pc + insn.imm; break;
        case Op::Jal:
            next_pc = pc + insn.imm;
            value = sequential_pc;
            break;
        case Op::Jalr:
            next_pc = (a + insn.imm) & ~1u;
            value = sequential_pc;
            break;
        case Op::Beq: if (a == b) next_pc = pc + insn.imm; break;
        case Op::Bne: if (a != b) next_pc = pc + insn.imm; break;
        case Op::Blt: if (static_cast<int32_t>(a) < static_cast<int32_t>(b)) next_pc = pc + insn.imm; break;
        case Op::Bge: if (static_cast<int32_t>(a) >= static_cast<int32_t>(b)) next_pc = pc + insn.imm; break;
        case Op::Bltu: if (a < b) next_pc = pc + insn.imm; break;
        case Op::Bgeu: if (a >= b) next_pc = pc + insn.imm; break;
        case Op::Load: {
            const uint32_t address = a + insn.imm;
            const unsigned size = 1u << (insn.variant & 3);
            if ((address & (size - 1)) != 0) return trap(4);
            const auto got = board.load(address, cycle);
            if (got.fault) return trap(5);
            value = got.word >> ((address & 3) * 8);
            if (size == 1) {
                value &= 0xff;
                if (insn.variant == 0) value = sign_extend<8>(value);
            } else if (size == 2) {
                value &= 0xffff;
                if (insn.variant == 1) value = sign_extend<16>(value);
            }
            break;
        }
        case Op::Store: {
            const uint32_t address = a + insn.imm;
            const unsigned size = 1u << insn.variant;
            if ((address & (size - 1)) != 0) return trap(6);
            const unsigned lane = address & 3;
            const unsigned mask = ((1u << size) - 1) << lane;
            if (!board.can_write(address, mask)) return trap(7);
            board.store(address, b << (lane * 8), mask);
            break;
        }
        case Op::Fence: break;
        case Op::Break: return trap(3);
        case Op::Call: return trap(11);
        case Op::Illegal: return trap(2);
    }
    if ((next_pc & 3) != 0) return trap(0);
    if (insn.rd != 0) registers_[insn.rd] = value;
    pc = next_pc;
    return true;
}

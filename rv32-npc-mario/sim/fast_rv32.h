#ifndef NPC_FAST_RV32_H
#define NPC_FAST_RV32_H

#include <array>
#include <cstdint>
#include <vector>

class Board;

class FastRv32 {
public:
    FastRv32(uint32_t start_pc, const std::array<uint32_t, 32> &registers);

    bool step(Board &board, uint64_t cycle);
    uint32_t a0() const { return registers_[10]; }

    uint32_t pc;
    uint32_t instruction = 0;
    bool halted = false;
    unsigned stop_cause = 0;

private:
    enum class Op : uint8_t {
        Illegal, Add, Sub, ShiftLeft, LessSigned, LessUnsigned, Xor, ShiftRight,
        ShiftArithmetic, Or, And, Mul, MulHigh, MulHighMixed, MulHighUnsigned,
        Div, DivUnsigned, Rem, RemUnsigned, Lui, Auipc, Jal, Jalr,
        Beq, Bne, Blt, Bge, Bltu, Bgeu, Load, Store, Fence, Break, Call
    };

    struct Decoded {
        uint32_t instruction = 0;
        uint32_t imm = 0;
        Op op = Op::Illegal;
        uint8_t rd = 0, rs1 = 0, rs2 = 0, variant = 0;
        bool rhs_immediate = false;
    };

    static Decoded decode(uint32_t instruction);
    bool trap(unsigned cause);

    static constexpr unsigned CacheEntries = 16384;
    std::array<uint32_t, 32> registers_;
    std::vector<Decoded> cache_;
};

#endif

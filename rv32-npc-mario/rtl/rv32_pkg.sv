package rv32_pkg;
    typedef enum logic [4:0] {
        ADD, SUB, SLL, SLT, SLTU, XOR_OP, SRL, SRA, OR_OP, AND_OP, PASS_B,
        MUL, MULH, MULHSU, MULHU, DIV, DIVU, REM, REMU
    } alu_op_t;

    typedef enum logic [2:0] {
        NO_BRANCH, BEQ, BNE, BLT, BGE, BLTU, BGEU
    } branch_t;

    typedef struct packed {
        logic legal;
        logic write_rd;
        logic a_is_pc;
        logic b_is_imm;
        logic load;
        logic store;
        logic jump;
        logic jump_reg;
        logic system_stop;
        logic [3:0] system_cause;
        logic [31:0] imm;
        alu_op_t alu_op;
        branch_t branch_op;
    } decode_t;
endpackage

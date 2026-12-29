module rv32_decode (
    input  logic [31:0] instruction,
    input  logic mini_mode,
    output rv32_pkg::decode_t ctrl
);
    import rv32_pkg::*;

    logic [6:0] opcode;
    logic [2:0] funct3;
    logic [6:0] funct7;
    logic [31:0] imm_i, imm_s, imm_b, imm_u, imm_j;
    logic mini_encoding, read_rs1, read_rs2;

    assign opcode = instruction[6:0];
    assign funct3 = instruction[14:12];
    assign funct7 = instruction[31:25];
    assign imm_i = {{20{instruction[31]}}, instruction[31:20]};
    assign imm_s = {{20{instruction[31]}}, instruction[31:25], instruction[11:7]};
    assign imm_b = {{19{instruction[31]}}, instruction[31], instruction[7],
                    instruction[30:25], instruction[11:8], 1'b0};
    assign imm_u = {instruction[31:12], 12'b0};
    assign imm_j = {{11{instruction[31]}}, instruction[31], instruction[19:12],
                    instruction[20], instruction[30:21], 1'b0};

    always_comb begin
        ctrl = '0;
        ctrl.legal = 1'b1;
        ctrl.alu_op = ADD;
        ctrl.imm = imm_i;
        mini_encoding = 1'b0;
        read_rs1 = 1'b0;
        read_rs2 = 1'b0;

        case (opcode)
            7'h37, 7'h17: begin // LUI, AUIPC
                ctrl.write_rd = 1'b1;
                ctrl.b_is_imm = 1'b1;
                ctrl.a_is_pc = (opcode == 7'h17);
                ctrl.imm = imm_u;
                if (opcode == 7'h37) begin
                    ctrl.alu_op = PASS_B;
                    mini_encoding = 1'b1;
                end
            end
            7'h6f: begin // JAL
                ctrl.write_rd = 1'b1;
                ctrl.jump = 1'b1;
                ctrl.imm = imm_j;
            end
            7'h67: begin // JALR
                ctrl.legal = (funct3 == 3'b000);
                read_rs1 = 1'b1;
                ctrl.write_rd = 1'b1;
                ctrl.jump = 1'b1;
                ctrl.jump_reg = 1'b1;
                mini_encoding = 1'b1;
            end
            7'h63: begin // Conditional branches
                read_rs1 = 1'b1;
                read_rs2 = 1'b1;
                ctrl.imm = imm_b;
                case (funct3)
                    3'b000: ctrl.branch_op = BEQ;
                    3'b001: ctrl.branch_op = BNE;
                    3'b100: ctrl.branch_op = BLT;
                    3'b101: ctrl.branch_op = BGE;
                    3'b110: ctrl.branch_op = BLTU;
                    3'b111: ctrl.branch_op = BGEU;
                    default: ctrl.legal = 1'b0;
                endcase
            end
            7'h03: begin // LB, LH, LW, LBU, LHU
                read_rs1 = 1'b1;
                ctrl.write_rd = 1'b1;
                ctrl.b_is_imm = 1'b1;
                ctrl.load = 1'b1;
                ctrl.legal = (funct3 <= 3'b010 || funct3 == 3'b100 || funct3 == 3'b101);
                mini_encoding = (funct3 == 3'b010 || funct3 == 3'b100);
            end
            7'h23: begin // SB, SH, SW
                read_rs1 = 1'b1;
                read_rs2 = 1'b1;
                ctrl.b_is_imm = 1'b1;
                ctrl.store = 1'b1;
                ctrl.imm = imm_s;
                ctrl.legal = (funct3 <= 3'b010);
                mini_encoding = (funct3 == 3'b000 || funct3 == 3'b010);
            end
            7'h13: begin // Register-immediate arithmetic
                read_rs1 = 1'b1;
                ctrl.write_rd = 1'b1;
                ctrl.b_is_imm = 1'b1;
                case (funct3)
                    3'b000: mini_encoding = 1'b1; // ADDI
                    3'b001: begin
                        ctrl.alu_op = SLL;
                        ctrl.legal = (funct7 == 7'h00);
                    end
                    3'b010: ctrl.alu_op = SLT;
                    3'b011: ctrl.alu_op = SLTU;
                    3'b100: ctrl.alu_op = XOR_OP;
                    3'b101: begin
                        ctrl.alu_op = (funct7 == 7'h20) ? SRA : SRL;
                        ctrl.legal = (funct7 == 7'h00 || funct7 == 7'h20);
                    end
                    3'b110: ctrl.alu_op = OR_OP;
                    3'b111: ctrl.alu_op = AND_OP;
                endcase
            end
            7'h33: begin // Register-register arithmetic and RV32M
                read_rs1 = 1'b1;
                read_rs2 = 1'b1;
                ctrl.write_rd = 1'b1;
                if (funct7 == 7'h01) begin
                    case (funct3)
                        3'b000: ctrl.alu_op = MUL;
                        3'b001: ctrl.alu_op = MULH;
                        3'b010: ctrl.alu_op = MULHSU;
                        3'b011: ctrl.alu_op = MULHU;
                        3'b100: ctrl.alu_op = DIV;
                        3'b101: ctrl.alu_op = DIVU;
                        3'b110: ctrl.alu_op = REM;
                        3'b111: ctrl.alu_op = REMU;
                    endcase
                end else begin
                    ctrl.legal = (funct7 == 7'h00 ||
                                  (funct7 == 7'h20 && (funct3 == 3'b000 || funct3 == 3'b101)));
                    mini_encoding = (funct7 == 7'h00 && funct3 == 3'b000);
                    case (funct3)
                        3'b000: ctrl.alu_op = (funct7 == 7'h20) ? SUB : ADD;
                        3'b001: ctrl.alu_op = SLL;
                        3'b010: ctrl.alu_op = SLT;
                        3'b011: ctrl.alu_op = SLTU;
                        3'b100: ctrl.alu_op = XOR_OP;
                        3'b101: ctrl.alu_op = (funct7 == 7'h20) ? SRA : SRL;
                        3'b110: ctrl.alu_op = OR_OP;
                        3'b111: ctrl.alu_op = AND_OP;
                    endcase
                end
            end
            7'h0f: ctrl.legal = (funct3 == 3'b000); // FENCE, in-order memory
            7'h73: begin
                case (instruction)
                    32'h00100073: begin // EBREAK
                        ctrl.system_stop = 1'b1;
                        ctrl.system_cause = 4'd3;
                        mini_encoding = 1'b1;
                    end
                    32'h00000073: begin // ECALL from the freestanding machine
                        ctrl.system_stop = 1'b1;
                        ctrl.system_cause = 4'd11;
                    end
                    default: ctrl.legal = 1'b0;
                endcase
            end
            default: ctrl.legal = 1'b0;
        endcase

        if (mini_mode) begin
            ctrl.legal = ctrl.legal && mini_encoding &&
                         !(read_rs1 && instruction[19]) &&
                         !(read_rs2 && instruction[24]) &&
                         !(ctrl.write_rd && instruction[11]);
        end
    end
endmodule

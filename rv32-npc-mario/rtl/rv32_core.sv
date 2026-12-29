module rv32_core #(
    parameter logic [31:0] RESET_PC = 32'h80000000
) (
    input  logic clk, reset, mini_mode,
    output logic [31:0] pc,
    input  logic [31:0] instruction,
    input  logic instruction_fault,

    output logic data_read, data_write,
    output logic [31:0] data_addr, data_wdata,
    output logic [3:0] data_wmask,
    input  logic [31:0] data_rdata,
    input  logic data_fault,

    output logic commit, commit_rd_enable,
    output logic [4:0] commit_rd,
    output logic [31:0] commit_rd_value,
    output logic [31:0] a0,
    output logic halted,
    output logic [3:0] stop_cause
);
    import rv32_pkg::*;

    decode_t ctrl;
    logic [31:0] rs1_value, rs2_value, alu_a, alu_b, alu_value;
    logic [31:0] pc_plus_4, target_base, target_offset, target, next_pc;
    logic [31:0] load_value;
    logic branch_taken, address_misaligned, active, stop;
    logic [3:0] cause;

    rv32_decode decoder (.instruction(instruction), .mini_mode(mini_mode), .ctrl(ctrl));

    rv32_regfile registers (
        .clk(clk), .reset(reset), .rs1(instruction[19:15]), .rs2(instruction[24:20]),
        .rd(commit_rd), .rd_enable(commit_rd_enable), .rd_value(commit_rd_value),
        .rs1_value(rs1_value), .rs2_value(rs2_value), .a0(a0)
    );

    assign alu_a = ctrl.a_is_pc ? pc : rs1_value;
    assign alu_b = ctrl.b_is_imm ? ctrl.imm : rs2_value;
    rv32_alu alu (.op(ctrl.alu_op), .a(alu_a), .b(alu_b), .result(alu_value));

    // Address generation is independent of the word returned by the data port.
    assign data_addr = rs1_value + ctrl.imm;
    rv32_lsu lsu (
        .funct3(instruction[14:12]), .byte_index(data_addr[1:0]), .read_word(data_rdata),
        .store_value(rs2_value), .misaligned(address_misaligned), .load_value(load_value),
        .write_word(data_wdata), .write_mask(data_wmask)
    );

    always_comb begin
        case (ctrl.branch_op)
            BEQ:  branch_taken = (rs1_value == rs2_value);
            BNE:  branch_taken = (rs1_value != rs2_value);
            BLT:  branch_taken = ($signed(rs1_value) < $signed(rs2_value));
            BGE:  branch_taken = ($signed(rs1_value) >= $signed(rs2_value));
            BLTU: branch_taken = (rs1_value < rs2_value);
            BGEU: branch_taken = (rs1_value >= rs2_value);
            default: branch_taken = 1'b0;
        endcase
    end

    assign pc_plus_4 = pc + 32'd4;
    assign target_base = ctrl.jump_reg ? rs1_value : pc;
    assign target_offset = target_base + ctrl.imm;
    assign target = ctrl.jump_reg ? {target_offset[31:1], 1'b0} : target_offset;
    assign next_pc = (ctrl.jump || branch_taken) ? target : pc_plus_4;

    assign active = !reset && !halted;
    assign data_read = active && !instruction_fault && ctrl.legal && ctrl.load && !address_misaligned;
    assign data_write = active && !instruction_fault && ctrl.legal && ctrl.store && !address_misaligned;

    always_comb begin
        stop = 1'b1;
        cause = 4'd0;
        if (pc[1:0] != 0) cause = 4'd0;
        else if (instruction_fault) cause = 4'd1;
        else if (!ctrl.legal) cause = 4'd2;
        else if (ctrl.system_stop) cause = ctrl.system_cause;
        else if (next_pc[1:0] != 0) cause = 4'd0;
        else if (ctrl.load && address_misaligned) cause = 4'd4;
        else if (ctrl.store && address_misaligned) cause = 4'd6;
        else if (data_read && data_fault) cause = 4'd5;
        else if (data_write && data_fault) cause = 4'd7;
        else stop = 1'b0;
    end

    assign commit = active && !stop;
    assign commit_rd_enable = commit && ctrl.write_rd && commit_rd != 0;
    assign commit_rd = instruction[11:7];
    assign commit_rd_value = ctrl.load ? load_value : ctrl.jump ? pc_plus_4 : alu_value;

    always_ff @(posedge clk) begin
        if (reset) begin
            pc <= RESET_PC;
            halted <= 1'b0;
            stop_cause <= 4'b0;
        end else if (!halted) begin
            if (stop) begin
                halted <= 1'b1;
                stop_cause <= cause;
            end else begin
                pc <= next_pc;
            end
        end
    end
endmodule

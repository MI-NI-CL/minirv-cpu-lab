// D4 MiniRV datapath: 16 registers and eight instructions in one cycle.
module minirv_core #(
    parameter logic [31:0] RESET_PC = 32'h80000000
) (
    input  logic clk, reset,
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
    logic legal, use_rs1, use_rs2, write_rd, add_register;
    logic load, store, upper, jump, breakpoint, word_access;
    logic [31:0] operand1, operand2, imm_i, imm_s, immediate;
    logic [31:0] sum, sequential_pc, next_pc, load_value;
    logic [7:0] load_byte;
    logic [4:0] lane_shift;
    logic active, misaligned_data, trap;
    logic [3:0] cause;

    assign imm_i = {{20{instruction[31]}}, instruction[31:20]};
    assign imm_s = {{20{instruction[31]}}, instruction[31:25], instruction[11:7]};
    assign breakpoint = (instruction == 32'h00100073);
    assign word_access = (instruction[14:12] == 3'b010);

    // IDU: only registers that an instruction really uses are range checked.
    always_comb begin
        legal = 1'b1;
        use_rs1 = 1'b0;
        use_rs2 = 1'b0;
        write_rd = 1'b0;
        add_register = 1'b0;
        load = 1'b0;
        store = 1'b0;
        upper = 1'b0;
        jump = 1'b0;
        case (instruction[6:0])
            7'h13: begin // ADDI
                legal = (instruction[14:12] == 3'b000);
                use_rs1 = 1'b1;
                write_rd = 1'b1;
            end
            7'h33: begin // ADD
                legal = (instruction[31:25] == 7'b0 && instruction[14:12] == 3'b000);
                use_rs1 = 1'b1;
                use_rs2 = 1'b1;
                write_rd = 1'b1;
                add_register = 1'b1;
            end
            7'h37: begin // LUI
                write_rd = 1'b1;
                upper = 1'b1;
            end
            7'h03: begin // LW, LBU
                legal = word_access || (instruction[14:12] == 3'b100);
                use_rs1 = 1'b1;
                write_rd = 1'b1;
                load = 1'b1;
            end
            7'h23: begin // SW, SB
                legal = word_access || (instruction[14:12] == 3'b000);
                use_rs1 = 1'b1;
                use_rs2 = 1'b1;
                store = 1'b1;
            end
            7'h67: begin // JALR
                legal = (instruction[14:12] == 3'b000);
                use_rs1 = 1'b1;
                write_rd = 1'b1;
                jump = 1'b1;
            end
            7'h73: legal = breakpoint; // Course simulation exit.
            default: legal = 1'b0;
        endcase
        legal = legal && !(use_rs1 && instruction[19]) &&
                         !(use_rs2 && instruction[24]) && !(write_rd && instruction[11]);
    end

    rv32_regfile #(.ADDR_WIDTH(4)) registers (
        .clk(clk), .reset(reset), .rs1(instruction[18:15]), .rs2(instruction[23:20]),
        .rd(commit_rd[3:0]), .rd_enable(commit_rd_enable), .rd_value(commit_rd_value),
        .rs1_value(operand1), .rs2_value(operand2), .a0(a0)
    );

    // EXU/IFU: the same data adder handles ADD, ADDI, addresses and JALR targets.
    assign immediate = store ? imm_s : imm_i;
    assign sum = operand1 + (add_register ? operand2 : immediate);
    assign sequential_pc = pc + 32'd4;
    assign next_pc = jump ? {sum[31:1], 1'b0} : sequential_pc;

    // LSU: a little-endian word from memory, with a byte selector for LBU/SB.
    assign data_addr = sum;
    assign lane_shift = {sum[1:0], 3'b000};
    assign load_byte = data_rdata[lane_shift +: 8];
    assign load_value = word_access ? data_rdata : {24'b0, load_byte};
    assign data_wmask = word_access ? 4'b1111 : (4'b0001 << sum[1:0]);
    assign data_wdata = operand2 << lane_shift;
    assign misaligned_data = word_access && (sum[1:0] != 0);
    assign active = !reset && !halted;
    assign data_read = active && legal && !instruction_fault && load && !misaligned_data;
    assign data_write = active && legal && !instruction_fault && store && !misaligned_data;

    always_comb begin
        trap = 1'b1;
        cause = 4'd0;
        if (pc[1:0] != 0) cause = 4'd0;
        else if (instruction_fault) cause = 4'd1;
        else if (!legal) cause = 4'd2;
        else if (breakpoint) cause = 4'd3;
        else if (next_pc[1:0] != 0) cause = 4'd0;
        else if (load && misaligned_data) cause = 4'd4;
        else if (store && misaligned_data) cause = 4'd6;
        else if (data_read && data_fault) cause = 4'd5;
        else if (data_write && data_fault) cause = 4'd7;
        else trap = 1'b0;
    end

    // WBU: update architectural state once, on the rising edge.
    assign commit = active && !trap;
    assign commit_rd = instruction[11:7];
    assign commit_rd_enable = commit && write_rd && commit_rd != 0;
    assign commit_rd_value = load ? load_value : jump ? sequential_pc :
                             upper ? {instruction[31:12], 12'b0} : sum;

    always_ff @(posedge clk) begin
        if (reset) begin
            pc <= RESET_PC;
            halted <= 1'b0;
            stop_cause <= 4'b0;
        end else if (!halted) begin
            if (trap) begin
                halted <= 1'b1;
                stop_cause <= cause;
            end else begin
                pc <= next_pc;
            end
        end
    end
endmodule

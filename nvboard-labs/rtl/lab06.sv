// 实验六 · 所有寄存器共用 clk。单步按钮产生一个周期的使能，长按不连跳。
module lab06_shift (
    input  logic clk, rst, step, serial_in,
    input  logic [7:0] data,
    input  logic [2:0] mode,
    output logic [7:0] q
);
    always_ff @(posedge clk) begin
        if (rst) q <= 0;
        else if (step) begin
            case (mode)
                3'b000: q <= 0;
                3'b001: q <= data;
                3'b010: q <= {1'b0, q[7:1]};
                3'b011: q <= {q[6:0], 1'b0};
                3'b100: q <= {q[7], q[7:1]};
                3'b101: q <= {serial_in, q[7:1]};
                3'b110: q <= {q[0], q[7:1]};
                3'b111: q <= {q[6:0], q[7]};
                default: q <= 0;
            endcase
        end
    end
endmodule

// 三级组合电路。每一级选择原值、左移或右移，三段位移量相加为 0..7。
module lab06_barrel (
    input  logic [7:0] data,
    input  logic [2:0] shamt,
    input  logic left, arith,
    output logic [7:0] result
);
    wire fill = arith & data[7];
    wire [7:0] s1 = !shamt[0] ? data :
                    left ? {data[6:0], 1'b0} : {fill, data[7:1]};
    wire [7:0] s2 = !shamt[1] ? s1 :
                    left ? {s1[5:0], 2'b00} : {{2{fill}}, s1[7:2]};
    assign result = !shamt[2] ? s2 :
                    left ? {s2[3:0], 4'b0} : {{4{fill}}, s2[7:4]};
endmodule

module lab06_lfsr (
    input  logic clk, rst, step, load_seed,
    input  logic [7:0] seed,
    output logic [7:0] state
);
    wire feedback = state[4] ^ state[3] ^ state[2] ^ state[0];
    always_ff @(posedge clk) begin
        if (rst) state <= 8'h01;
        else if (load_seed) state <= (seed == 0) ? 8'h01 : seed;
        else if (step) state <= (state == 0) ? 8'h01 : {feedback, state[7:1]};
    end
endmodule

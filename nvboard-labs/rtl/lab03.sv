// 实验三  从一位全加器搭建四位补码加减法器和 ALU
module lab03_full_adder (
    input  logic a, b, cin,
    output logic sum, cout
);
    logic propagate;
    assign propagate = a ^ b;
    assign sum = propagate ^ cin;
    assign cout = (a & b) | (propagate & cin);
endmodule

module lab03_add_sub (
    input  logic [3:0] a, b,
    input  logic sub,
    output logic [3:0] sum,
    output logic carry, overflow, zero, borrow
);
    logic [3:0] b_eff;
    logic [4:0] c;

    // 减法时逐位翻转 B，并在最低位送入 1，得到 A + (~B) + 1。
    assign b_eff = b ^ {4{sub}};
    assign c[0] = sub;
    for (genvar i = 0; i < 4; i++) begin : g_ripple
        lab03_full_adder u_fa (
            .a(a[i]), .b(b_eff[i]), .cin(c[i]), .sum(sum[i]), .cout(c[i+1])
        );
    end
    // 符号位的进位输入和输出不同时发生有符号溢出。
    assign overflow = c[3] ^ c[4];
    assign carry = c[4];
    assign borrow = sub & ~c[4];
    assign zero = ~|sum;
endmodule

module lab03 (
    input  logic [3:0] a, b,
    input  logic [2:0] op,
    output logic [3:0] result,
    output logic carry, overflow, zero, borrow
);
    logic [3:0] sum;
    logic sub, arithmetic, raw_carry, raw_overflow, raw_zero, raw_borrow;

    // 两种比较与减法共用同一条数据通路。
    assign sub = (op == 3'b001) | (op == 3'b110) | (op == 3'b111);
    assign arithmetic = (op == 3'b000) | (op == 3'b001);
    lab03_add_sub u_add_sub (
        .a(a), .b(b), .sub(sub), .sum(sum),
        .carry(raw_carry), .overflow(raw_overflow), .zero(raw_zero), .borrow(raw_borrow)
    );

    always_comb begin
        case (op)
            3'b000, 3'b001: result = sum;
            3'b010: result = ~a;
            3'b011: result = a & b;
            3'b100: result = a | b;
            3'b101: result = a ^ b;
            // 有符号小于：若 A-B 溢出，须翻转截断后结果的符号位。
            3'b110: result = {3'b000, sum[3] ^ raw_overflow};
            3'b111: result = {3'b000, raw_zero};
            default: result = '0;
        endcase
    end

    assign carry = arithmetic & raw_carry;
    assign overflow = arithmetic & raw_overflow;
    assign borrow = arithmetic & raw_borrow;
    assign zero = ~|result;
endmodule

module rv32_alu (
    input  rv32_pkg::alu_op_t op,
    input  logic [31:0] a, b,
    output logic [31:0] result
);
    import rv32_pkg::*;
    logic [63:0] product;
    logic signed [32:0] mul_a, mul_b;
    logic signed_overflow;

    // One multiplier covers the three high-half variants and the low half.
    assign mul_a = $signed({(op != MULHU) && a[31], a});
    assign mul_b = $signed({(op == MULH) && b[31], b});
    assign product = 64'(mul_a * mul_b);
    assign signed_overflow = (a == 32'h80000000 && b == 32'hffffffff);

    always_comb begin
        case (op)
            ADD:    result = a + b;
            SUB:    result = a - b;
            SLL:    result = a << b[4:0];
            SLT:    result = {31'b0, $signed(a) < $signed(b)};
            SLTU:   result = {31'b0, a < b};
            XOR_OP: result = a ^ b;
            SRL:    result = a >> b[4:0];
            SRA:    result = $unsigned($signed(a) >>> b[4:0]);
            OR_OP:  result = a | b;
            AND_OP: result = a & b;
            PASS_B: result = b;
            MUL:    result = product[31:0];
            MULH, MULHSU, MULHU: result = product[63:32];
            DIV:    result = b == 0 ? 32'hffffffff :
                             signed_overflow ? a : $unsigned($signed(a) / $signed(b));
            DIVU:   result = b == 0 ? 32'hffffffff : a / b;
            REM:    result = b == 0 ? a :
                             signed_overflow ? 32'b0 : $unsigned($signed(a) % $signed(b));
            REMU:   result = b == 0 ? a : a % b;
            default: result = 32'b0;
        endcase
    end
endmodule

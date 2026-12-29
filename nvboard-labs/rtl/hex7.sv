// NVBoard 引脚从 bit7 到 bit0 分别是 a b c d e f g 小数点，低电平点亮。
module hex7(input logic [3:0] digit, input logic show, output logic [7:0] seg);
    logic [6:0] lit;
    always_comb begin
        case (digit)
            4'h0: lit = 7'b1111110;  4'h1: lit = 7'b0110000;
            4'h2: lit = 7'b1101101;  4'h3: lit = 7'b1111001;
            4'h4: lit = 7'b0110011;  4'h5: lit = 7'b1011011;
            4'h6: lit = 7'b1011111;  4'h7: lit = 7'b1110000;
            4'h8: lit = 7'b1111111;  4'h9: lit = 7'b1111011;
            4'ha: lit = 7'b1110111;  4'hb: lit = 7'b0011111;
            4'hc: lit = 7'b1001110;  4'hd: lit = 7'b0111101;
            4'he: lit = 7'b1001111;  4'hf: lit = 7'b1000111;
            default: lit = 0;
        endcase
    end
    assign seg = show ? {~lit, 1'b1} : 8'hff;
endmodule

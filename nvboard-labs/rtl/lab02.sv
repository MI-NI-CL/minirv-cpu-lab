// 实验二  8-3 高位优先编码、3-8 译码及格雷码转换
module lab02_encoder (
    input  logic [7:0] data,
    input  logic en,
    output logic [2:0] code,
    output logic valid
);
    // bit 0 单独置位与所有输入为零的编码都是 0，用 valid 区分。
    assign valid = en & (|data);
    assign code = !valid  ? 3'd0 :
                  data[7] ? 3'd7 :
                  data[6] ? 3'd6 :
                  data[5] ? 3'd5 :
                  data[4] ? 3'd4 :
                  data[3] ? 3'd3 :
                  data[2] ? 3'd2 :
                  data[1] ? 3'd1 : 3'd0;
endmodule

module lab02_decoder (
    input  logic [2:0] code,
    input  logic valid,
    output logic [7:0] decoded
);
    // 译码后只保留最高优先级的一个请求。
    assign decoded = valid ? (8'b0000_0001 << code) : 8'b0;
endmodule

module lab02 (
    input  logic [7:0] data,
    input  logic en,
    output logic [2:0] code,
    output logic valid,
    output logic [7:0] decoded, gray, gray_back
);
    lab02_encoder u_enc (.data(data), .en(en), .code(code), .valid(valid));
    lab02_decoder u_dec (.code(code), .valid(valid), .decoded(decoded));

    // 格雷码独立于编码器的使能。逆变换每位取从最高位到该位的异或。
    assign gray = data ^ (data >> 1);
    for (genvar i = 0; i < 8; i++) begin : g_gray_decode
        assign gray_back[i] = ^gray[7:i];
    end
endmodule

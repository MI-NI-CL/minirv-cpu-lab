// 实验一  二位四选一选择器
// 选择器模板：每一项由“编号、数据”组成。各编号必须互不相同。
// 将编号匹配的数据送出，其余项贡献 0，未命中时输出 0。
module lab01_mux_key #(
    parameter int N = 4,
    parameter int KEY_W = 2,
    parameter int DATA_W = 2
) (
    input  logic [KEY_W-1:0] key,
    input  logic [N-1:0][KEY_W+DATA_W-1:0] entries,
    output logic [DATA_W-1:0] value
);
    always_comb begin
        value = '0;
        for (int i = 0; i < N; i++) begin
            if (key == entries[i][KEY_W+DATA_W-1:DATA_W])
                value = value | entries[i][DATA_W-1:0];
        end
    end
endmodule

module lab01 (
    input  logic [1:0] x0, x1, x2, x3, sel,
    output logic [1:0] f
);
    lab01_mux_key #(.N(4), .KEY_W(2), .DATA_W(2)) u_mux (
        .key(sel),
        .entries({2'b00, x0, 2'b01, x1, 2'b10, x2, 2'b11, x3}),
        .value(f)
    );
endmodule

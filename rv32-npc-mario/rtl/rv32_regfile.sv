module rv32_regfile #(
    parameter int ADDR_WIDTH = 5
) (
    input  logic clk, reset,
    input  logic [ADDR_WIDTH-1:0] rs1, rs2, rd,
    input  logic rd_enable,
    input  logic [31:0] rd_value,
    output logic [31:0] rs1_value, rs2_value, a0
);
    localparam int REG_COUNT = 1 << ADDR_WIDTH;
    logic [31:0] gpr [0:REG_COUNT-1];

    assign rs1_value = (rs1 == 0) ? 32'b0 : gpr[rs1];
    assign rs2_value = (rs2 == 0) ? 32'b0 : gpr[rs2];
    assign a0 = gpr[10];

    always_ff @(posedge clk) begin
        if (reset) begin
            for (int i = 0; i < REG_COUNT; i++) gpr[i] <= 0;
        end else if (rd_enable && rd != 0) begin
            gpr[rd] <= rd_value;
        end
    end
endmodule

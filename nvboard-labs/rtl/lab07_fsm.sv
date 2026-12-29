// 九状态 Moore 机。0 是初态，1..4 记录连续 0，5..8 记录连续 1。
module lab07_fsm (
    input  logic clk, rst, step, reset_n, w,
    output logic [3:0] state,
    output logic z
);
    logic [3:0] next_state;
    always_comb begin
        if (w) begin
            case (state)
                5, 6, 7: next_state = state + 4'd1;
                8:       next_state = 4'd8;
                default: next_state = 4'd5;
            endcase
        end else begin
            case (state)
                1, 2, 3: next_state = state + 4'd1;
                4:       next_state = 4'd4;
                default: next_state = 4'd1;
            endcase
        end
    end
    always_ff @(posedge clk) begin
        if (rst) state <= 4'd0;
        else if (step) state <= reset_n ? next_state : 4'd0;
    end
    assign z = (state == 4) || (state == 8);
endmodule

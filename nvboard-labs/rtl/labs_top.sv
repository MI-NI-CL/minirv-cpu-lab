// 板级顶层。lab 来自仿真器的实验选择，其余交互都通过 NVBoard 的引脚。
// digits 与 visible 同时送给数码管译码器和调试器，后者只观察电路。
module labs_top (
    input  logic clk, rst,
    input  logic [2:0] lab,
    input  logic [15:0] sw,
    input  logic [4:0] btn,       // L U C D R
    input  logic ps2_clk, ps2_data,
    output logic [15:0] ledr,
    output logic [7:0] seg0, seg1, seg2, seg3, seg4, seg5, seg6, seg7,
    output logic [31:0] digits,
    output logic [7:0] visible,
    output logic frame_error
);
    logic [1:0] f;
    lab01 mux(.x0(sw[3:2]), .x1(sw[5:4]), .x2(sw[7:6]), .x3(sw[9:8]),
              .sel(sw[1:0]), .f);

    logic [2:0] code;
    logic valid;
    logic [7:0] decoded, gray, gray_back;
    // 第 8 号开关上拨时禁用编码器，默认直接拨动 SW0..7 即可使用。
    lab02 enc(.data(sw[7:0]), .en(!sw[8]), .code, .valid, .decoded, .gray, .gray_back);

    logic [3:0] result;
    logic carry, overflow, zero, borrow;
    lab03 alu(.a(sw[3:0]), .b(sw[7:4]), .op(sw[10:8]), .result,
              .carry, .overflow, .zero, .borrow);

    logic [3:0] last_btn;
    wire [3:0] pulse_keys = {btn[4:2],btn[0]};
    always_ff @(posedge clk) last_btn <= rst ? '0 : pulse_keys;
    wire [3:0] edge_btn = pulse_keys & ~last_btn;
    wire clear = rst | btn[1];  // D 复位
    wire middle = edge_btn[1];
    logic [7:0] q, barrel, random_byte;
    lab06_shift shift_reg(.clk, .rst(clear), .step(middle | edge_btn[3]),
        .serial_in(sw[11]), .data(sw[7:0]), .mode(sw[10:8]), .q);
    lab06_barrel shifter(.data(sw[7:0]), .shamt(sw[10:8]),
        .left(sw[12]), .arith(sw[13]), .result(barrel));
    lab06_lfsr lfsr(.clk, .rst(clear), .step(middle | edge_btn[0]),
        .load_seed(edge_btn[2]), .seed(sw[7:0]), .state(random_byte));

    logic [3:0] state;
    logic z;
    lab07_fsm detector(.clk, .rst(clear), .step(middle), .reset_n(sw[0]),
                       .w(sw[1]), .state, .z);
    logic [7:0] scan, ascii_code, count;
    logic pressed, shift_on, ctrl_on, bad_frame;
    lab07 keyboard(.clk, .rst(clear), .ps2_clk, .ps2_data, .scan, .ascii_code,
                   .count, .pressed, .shift_on, .ctrl_on, .frame_error);
    always_ff @(posedge clk) begin
        if (clear) bad_frame <= 0;
        else if (frame_error) bad_frame <= 1;
    end

    always_comb begin
        ledr = '0;
        digits = '0;
        visible = '0;
        case (lab)
            3'd1: begin
                ledr[1:0] = f;
                digits = {2'b0, sw[9:8], 2'b0, sw[7:6], 2'b0, sw[5:4], 2'b0, sw[3:2],
                          6'b0, sw[1:0], 6'b0, f};
                visible = 8'b1111_0101;
            end
            3'd2: begin
                ledr = {decoded, 3'b0, valid, 1'b0, code};
                digits = {gray_back, gray, sw[7:0], 5'b0, code};
                visible = {7'b1111110, valid};
            end
            3'd3: begin
                ledr = {8'b0, borrow, zero, overflow, carry, result};
                digits = {5'b0, sw[10:8], 4'b0, sw[3:0], 4'b0, sw[7:4], 4'b0, result};
                visible = 8'h55;
            end
            3'd6: begin
                ledr = {sw[15] ? sw[7:0] : q, sw[14] ? barrel : random_byte};
                digits = {sw[7:0], barrel, q, random_byte};
                visible = 8'hff;
            end
            3'd7: begin
                ledr = {4'b0, bad_frame, ctrl_on, shift_on, pressed, state, 3'b0, z};
                digits = {8'h00, count, ascii_code, scan};
                visible = {4'b0011, {4{pressed}}};
            end
            default: begin end
        endcase
    end
    wire [63:0] segments;
    for (genvar i = 0; i < 8; i++) begin : display
        hex7 digit_decoder(.digit(digits[4*i +: 4]), .show(visible[i]),
                           .seg(segments[8*i +: 8]));
    end
    assign {seg7,seg6,seg5,seg4,seg3,seg2,seg1,seg0} = segments;
endmodule

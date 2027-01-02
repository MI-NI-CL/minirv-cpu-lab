// 实验七 · PS/2 键盘输入（扫描码集 2）
// 两级状态机：串行帧 -> 扫描码字节 -> 按键状态。所有寄存器都使用板上系统时钟。
module lab07 (
    input  logic clk, rst, ps2_clk, ps2_data,
    output logic [7:0] scan, ascii_code, count,
    output logic pressed, shift_on, ctrl_on, frame_error
);
    logic [7:0] code;
    logic valid;
    lab07_ps2_rx rx (
        .clk, .rst, .ps2_clk, .ps2_data, .code, .valid, .frame_error
    );

    // 每个普通按键对应两种字形。返回零表示不属于本实验支持的字符键。
    function automatic logic [7:0] to_ascii(input logic [7:0] key, input logic shifted);
        case (key)
            8'h1c: to_ascii = shifted ? "A" : "a";
            8'h32: to_ascii = shifted ? "B" : "b";
            8'h21: to_ascii = shifted ? "C" : "c";
            8'h23: to_ascii = shifted ? "D" : "d";
            8'h24: to_ascii = shifted ? "E" : "e";
            8'h2b: to_ascii = shifted ? "F" : "f";
            8'h34: to_ascii = shifted ? "G" : "g";
            8'h33: to_ascii = shifted ? "H" : "h";
            8'h43: to_ascii = shifted ? "I" : "i";
            8'h3b: to_ascii = shifted ? "J" : "j";
            8'h42: to_ascii = shifted ? "K" : "k";
            8'h4b: to_ascii = shifted ? "L" : "l";
            8'h3a: to_ascii = shifted ? "M" : "m";
            8'h31: to_ascii = shifted ? "N" : "n";
            8'h44: to_ascii = shifted ? "O" : "o";
            8'h4d: to_ascii = shifted ? "P" : "p";
            8'h15: to_ascii = shifted ? "Q" : "q";
            8'h2d: to_ascii = shifted ? "R" : "r";
            8'h1b: to_ascii = shifted ? "S" : "s";
            8'h2c: to_ascii = shifted ? "T" : "t";
            8'h3c: to_ascii = shifted ? "U" : "u";
            8'h2a: to_ascii = shifted ? "V" : "v";
            8'h1d: to_ascii = shifted ? "W" : "w";
            8'h22: to_ascii = shifted ? "X" : "x";
            8'h35: to_ascii = shifted ? "Y" : "y";
            8'h1a: to_ascii = shifted ? "Z" : "z";
            8'h45: to_ascii = shifted ? ")" : "0";
            8'h16: to_ascii = shifted ? "!" : "1";
            8'h1e: to_ascii = shifted ? "@" : "2";
            8'h26: to_ascii = shifted ? "#" : "3";
            8'h25: to_ascii = shifted ? "$" : "4";
            8'h2e: to_ascii = shifted ? "%" : "5";
            8'h36: to_ascii = shifted ? "^" : "6";
            8'h3d: to_ascii = shifted ? "&" : "7";
            8'h3e: to_ascii = shifted ? "*" : "8";
            8'h46: to_ascii = shifted ? "(" : "9";
            8'h0e: to_ascii = shifted ? "~" : 8'h60;  // 反引号
            8'h4e: to_ascii = shifted ? "_" : "-";
            8'h55: to_ascii = shifted ? "+" : "=";
            8'h54: to_ascii = shifted ? "{" : "[";
            8'h5b: to_ascii = shifted ? "}" : "]";
            8'h5d: to_ascii = shifted ? "|" : 8'h5c;  // 反斜杠
            8'h4c: to_ascii = shifted ? ":" : ";";
            8'h52: to_ascii = shifted ? 8'h22 : 8'h27;
            8'h41: to_ascii = shifted ? "<" : ",";
            8'h49: to_ascii = shifted ? ">" : ".";
            8'h4a: to_ascii = shifted ? "?" : "/";
            8'h29: to_ascii = " ";
            8'h0d: to_ascii = 8'h09; // Tab
            8'h5a: to_ascii = 8'h0d; // Enter
            8'h66: to_ascii = 8'h08; // Backspace
            8'h76: to_ascii = 8'h1b; // Escape
            default: to_ascii = 8'h00;
        endcase
    endfunction

    // 通码 xx，断码 F0 xx，扩展键在两者之前多一字节 E0。
    typedef enum logic [1:0] {NORMAL, RELEASE_KEY, EXT, EXT_RELEASE} prefix_t;
    prefix_t state;
    logic [1:0] shifts, ctrls;
    logic [127:0] held; // 支持的普通字符键扫描码均小于 128
    wire extended_key = (state == EXT) || (state == EXT_RELEASE);
    wire releasing = (state == RELEASE_KEY) || (state == EXT_RELEASE);
    wire [7:0] character = to_ascii(code, shift_on);
    assign shift_on = |shifts;
    assign ctrl_on  = |ctrls;

    always_ff @(posedge clk) begin
        if (rst) begin
            state      <= NORMAL;
            held       <= '0;
            shifts     <= '0;
            ctrls      <= '0;
            pressed    <= 1'b0;
            count      <= '0;
            scan       <= '0;
            ascii_code <= '0;
        end else if (frame_error) begin
            state <= NORMAL; // 丢弃坏帧及它可能携带的扩展/断码前缀
        end else if (valid) begin
            case (code)
                8'he0: state <= EXT;
                8'hf0: state <= extended_key ? EXT_RELEASE : RELEASE_KEY;
                default: begin
                    state <= NORMAL;
                    // 左右修饰键分开保存，同时按下时仅释放一侧仍有效。
                    if (code == 8'h14) begin
                        ctrls[extended_key] <= !releasing;
                    end else if (!extended_key) begin
                        if (code == 8'h12 || code == 8'h59) begin
                            shifts[code == 8'h59] <= !releasing;
                        end else if (character != 0) begin
                            // 仅第一次收到通码时计数并锁存字符，长按的重复通码无效。
                            held[code[6:0]] <= !releasing;
                            if (releasing && scan == code) begin
                                pressed    <= 1'b0;
                                scan       <= '0;
                                ascii_code <= '0;
                            end else if (!releasing && !held[code[6:0]]) begin
                                pressed    <= 1'b1;
                                scan       <= code;
                                ascii_code <= character;
                                count      <= count + 8'd1;
                            end
                        end
                    end
                end
            endcase
        end
    end
endmodule

module lab07_ps2_rx (
    input  logic clk, rst, ps2_clk, ps2_data,
    output logic [7:0] code,
    output logic valid, frame_error
);
    // 双触发器同步外部信号。再延迟一个系统时钟周期，检测 PS/2 时钟下降沿。
    logic [2:0] clk_sync;
    logic [1:0] data_sync;
    wire falling = clk_sync[2] && !clk_sync[1];
    always_ff @(posedge clk) begin
        if (rst) begin
            clk_sync  <= '0; // NVBoard 在第一帧之前保持低电平
            data_sync <= '1;
        end else begin
            clk_sync  <= {clk_sync[1:0], ps2_clk};
            data_sync <= {data_sync[0], ps2_data};
        end
    end

    logic [3:0] bit_count;
    logic [9:0] bits;
    logic [16:0] gap;
    always_ff @(posedge clk) begin
        if (rst) begin
            bit_count   <= '0;
            bits        <= '0;
            gap         <= '0;
            code        <= '0;
            valid       <= 1'b0;
            frame_error <= 1'b0;
        end else begin
            valid       <= 1'b0;
            frame_error <= 1'b0;
            if (falling) begin
                gap <= '0;
                if (bit_count < 10) begin
                    // 起始位、低位在前的 8 个数据位、奇校验位依次移入。
                    bits <= {data_sync[1], bits[9:1]};
                    bit_count <= bit_count + 4'd1;
                end else begin
                    // 第 11 个下降沿采样停止位。坏帧不能改变按键状态。
                    bit_count <= '0;
                    if (!bits[0] && (^bits[9:1]) && data_sync[1]) begin
                        code  <= bits[8:1];
                        valid <= 1'b1;
                    end else frame_error <= 1'b1;
                end
            end else if (bit_count != 0) begin
                // 帧内超时后重新对齐，50 MHz 下最多等待约 2.6 ms。
                gap <= gap + 17'd1;
                if (&gap) begin
                    bit_count <= '0;
                    frame_error <= 1'b1;
                end
            end
        end
    end
endmodule

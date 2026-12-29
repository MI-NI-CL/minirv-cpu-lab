module rv32_lsu (
    input  logic [2:0] funct3,
    input  logic [1:0] byte_index,
    input  logic [31:0] read_word,
    input  logic [31:0] store_value,
    output logic misaligned,
    output logic [31:0] load_value,
    output logic [31:0] write_word,
    output logic [3:0] write_mask
);
    logic [31:0] shifted;
    logic [4:0] shift_bits;

    assign shift_bits = {byte_index, 3'b000};
    assign shifted = read_word >> shift_bits;
    assign write_word = store_value << shift_bits;

    always_comb begin
        case (funct3)
            3'b000: load_value = {{24{shifted[7]}}, shifted[7:0]};
            3'b001: load_value = {{16{shifted[15]}}, shifted[15:0]};
            3'b010: load_value = shifted;
            3'b100: load_value = {24'b0, shifted[7:0]};
            3'b101: load_value = {16'b0, shifted[15:0]};
            default: load_value = 32'b0;
        endcase
    end

    always_comb begin
        case (funct3[1:0])
            2'd0: begin
                misaligned = 1'b0;
                write_mask = 4'b0001 << byte_index;
            end
            2'd1: begin
                misaligned = byte_index[0];
                write_mask = 4'b0011 << byte_index;
            end
            2'd2: begin
                misaligned = (byte_index != 0);
                write_mask = 4'b1111;
            end
            default: begin
                misaligned = 1'b1;
                write_mask = 4'b0000;
            end
        endcase
    end
endmodule

`timescale 1ns/1ps

module sw_chain #(parameter P = 25, parameter AW = 9, parameter HW = 9) (
    input clk,
    input mclr,
    input [2*P-1:0] qry,
    input [P-1:0] en,
    input [AW-1:0] tbase,
    input in_valid,
    input in_first,
    input [1:0] in_ref,
    input [3:0] in_bv,
    input [1:0] in_bp,
    input in_bz,
    output out_valid,
    output [3:0] out_v,
    output [1:0] out_p,
    output out_z,
    output [P-1:0] tb_we,
    output [AW*P-1:0] tb_addr,
    output [4*P-1:0] tb_data,
    output [HW*P-1:0] h_max,
    output [AW*P-1:0] a_max
);

    reg in_valid_r = 1'b0;
    reg in_bz_r = 1'b0;
    reg [3:0] in_bv_r = 4'd0;
    reg [1:0] in_bp_r = 2'd0;
    reg [3:0] in_t2_r = 4'hD;
    function [3:0] tsum(input [1:0] c, input [3:0] x);
        integer r;
        begin
            r = c + ($signed({{28{x[3]}}, x})) - 3;
            tsum = r[3:0];
        end
    endfunction
    always @(posedge clk) begin
        in_valid_r <= in_valid;
        in_bz_r <= in_bz;
        in_bv_r <= in_bv;
        in_bp_r <= in_bp;
        in_t2_r <= tsum(in_bp, in_bv);
    end

    wire [4*P-1:0] v_w;
    wire [2*P-1:0] p_w;
    wire [4*P-1:0] t2_w;
    wire [P-1:0] z_w;
    wire [2*P-1:0] c_w;
    wire [P-1:0] vl_w;
    wire [P-1:0] fs_w;

    genvar k;
    generate
        for (k = 0; k < P; k = k + 1) begin : g
            if (k == 0) begin : first_pe
                sw_pe #(.AW(AW), .HW(HW)) pe (
                    .clk(clk), .mclr(mclr),
                    .qnext(qry[1:0]), .en_next(en[0]), .tbase(tbase),
                    .vU_in(in_bv_r), .t2_in(in_t2_r), .pU_in(in_bp_r), .zU_in(in_bz_r), .ch_nx(in_ref),
                    .vl_in(in_valid_r), .fsn(in_first),
                    .v_o(v_w[3:0]), .t2_o(t2_w[3:0]), .p_o(p_w[1:0]), .z_o(z_w[0]),
                    .ch_o(c_w[1:0]), .vl_o(vl_w[0]), .fs_o(fs_w[0]),
                    .tb_we(tb_we[0]), .tb_addr(tb_addr[AW-1:0]), .tb_data(tb_data[3:0]),
                    .h_max(h_max[HW-1:0]), .a_max(a_max[AW-1:0])
                );
            end else begin : next_pe
                sw_pe #(.AW(AW), .HW(HW)) pe (
                    .clk(clk), .mclr(mclr),
                    .qnext(qry[2*k +: 2]), .en_next(en[k]), .tbase(tbase),
                    .vU_in(v_w[4*(k-1) +: 4]), .t2_in(t2_w[4*(k-1) +: 4]), .pU_in(p_w[2*(k-1) +: 2]), .zU_in(z_w[k-1]),
                    .ch_nx(c_w[2*(k-1) +: 2]),
                    .vl_in(vl_w[k-1]), .fsn(fs_w[k-1]),
                    .v_o(v_w[4*k +: 4]), .t2_o(t2_w[4*k +: 4]), .p_o(p_w[2*k +: 2]), .z_o(z_w[k]),
                    .ch_o(c_w[2*k +: 2]), .vl_o(vl_w[k]), .fs_o(fs_w[k]),
                    .tb_we(tb_we[k]), .tb_addr(tb_addr[AW*k +: AW]), .tb_data(tb_data[4*k +: 4]),
                    .h_max(h_max[HW*k +: HW]), .a_max(a_max[AW*k +: AW])
                );
            end
        end
    endgenerate

    assign out_valid = vl_w[P-1];
    assign out_v = v_w[4*(P-1) +: 4];
    assign out_p = p_w[2*(P-1) +: 2];
    assign out_z = z_w[P-1];

endmodule

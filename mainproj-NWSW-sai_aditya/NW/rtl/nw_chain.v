`timescale 1ns/1ps

module nw_chain #(parameter P = 25, parameter AW = 9, parameter KWC = 5) (
    input clk,
    input [2*P-1:0] qry,
    input [KWC-1:0] tap_k,
    input [3:0] u00,
    input [AW-1:0] tbase,
    input in_valid,
    input in_ls,
    input in_first,
    input [1:0] in_ref,
    input [3:0] in_bv,
    input [1:0] in_bp,
    output reg tap_valid = 1'b0,
    output reg [3:0] tap_v = 4'd0,
    output out_valid,
    output out_ls,
    output [3:0] out_v,
    output [1:0] out_p,
    output [P-1:0] tb_we,
    output [AW*P-1:0] tb_addr,
    output [4*P-1:0] tb_data
);

    reg in_valid_r = 1'b0;
    reg in_ls_r = 1'b0;
    reg [3:0] in_bv_r = 4'd0;
    reg [1:0] in_bp_r = 2'd0;
    always @(posedge clk) begin
        in_valid_r <= in_valid;
        in_ls_r <= in_ls;
        in_bv_r <= in_bv;
        in_bp_r <= in_bp;
    end

    wire [4*P-1:0] v_w;
    wire [2*P-1:0] p_w;
    wire [2*P-1:0] c_w;
    wire [P-1:0] vl_w;
    wire [P-1:0] fs_w;
    reg [P-1:0] ls_w = {P{1'b0}};
    always @(posedge clk) ls_w <= {ls_w[P-2:0], in_ls_r};

    genvar k;
    generate
        for (k = 0; k < P; k = k + 1) begin : g
            if (k == 0) begin : first_pe
                nw_pe #(.AW(AW)) pe (
                    .clk(clk),
                    .qnext(qry[1:0]),
                    .ul_init(u00),
                    .tbase(tbase),
                    .vU_in(in_bv_r),
                    .pU_in(in_bp_r),
                    .ch_nx(in_ref),
                    .vl_in(in_valid_r),
                    .fsn(in_first),
                    .v_o(v_w[3:0]),
                    .p_o(p_w[1:0]),
                    .ch_o(c_w[1:0]),
                    .vl_o(vl_w[0]),
                    .fs_o(fs_w[0]),
                    .tb_we(tb_we[0]),
                    .tb_addr(tb_addr[AW-1:0]),
                    .tb_data(tb_data[3:0])
                );
            end else begin : next_pe
                nw_pe #(.AW(AW)) pe (
                    .clk(clk),
                    .qnext(qry[2*k +: 2]),
                    .ul_init(4'b1111),
                    .tbase(tbase),
                    .vU_in(v_w[4*(k-1) +: 4]),
                    .pU_in(p_w[2*(k-1) +: 2]),
                    .ch_nx(c_w[2*(k-1) +: 2]),
                    .vl_in(vl_w[k-1]),
                    .fsn(fs_w[k-1]),
                    .v_o(v_w[4*k +: 4]),
                    .p_o(p_w[2*k +: 2]),
                    .ch_o(c_w[2*k +: 2]),
                    .vl_o(vl_w[k]),
                    .fs_o(fs_w[k]),
                    .tb_we(tb_we[k]),
                    .tb_addr(tb_addr[AW*k +: AW]),
                    .tb_data(tb_data[4*k +: 4])
                );
            end
        end
    endgenerate

    always @(posedge clk) begin
        tap_valid <= vl_w[tap_k] & ls_w[tap_k];
        tap_v <= v_w[4*tap_k +: 4];
    end

    assign out_valid = vl_w[P-1];
    assign out_ls = ls_w[P-1];
    assign out_v = v_w[4*(P-1) +: 4];
    assign out_p = p_w[2*(P-1) +: 2];

endmodule

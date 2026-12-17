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
    always @(posedge clk) begin
        in_valid_r <= in_valid;
        in_bz_r <= in_bz;
        in_bv_r <= in_bv;
        in_bp_r <= in_bp;
    end

    // mclr clears the per-PE best score / address registers (500 loads in all).
    // It reaches the PEs through two register tiers: NQ copies, then one copy
    // per PE. That delays the clear by 2 cycles. Safe: do_start is cycle t,
    // mclr is high in t+1 (clear applied at the end of t+1 in the original),
    // and the first update of PE 0's h_max/a_max can only happen at the end of
    // t+5 (in_valid t+2, in_valid_r t+3, vl_o t+4, vl2 t+5). The clear now
    // lands at the end of t+3, still two cycles earlier and never in the same
    // cycle as an update.
    localparam NQ = (P < 4) ? P : 4;
    (* dont_touch = "true" *) reg [NQ-1:0] mclr_a = {NQ{1'b0}};
    always @(posedge clk) mclr_a <= {NQ{mclr}};

    wire [4*P-1:0] v_w;
    wire [2*P-1:0] p_w;
    wire [P-1:0] z_w;
    wire [2*P-1:0] c_w;
    wire [P-1:0] vl_w;
    wire [P-1:0] fs_w;

    genvar k;
    generate
        for (k = 0; k < P; k = k + 1) begin : g
            (* dont_touch = "true" *) reg mclr_p = 1'b0;
            always @(posedge clk) mclr_p <= mclr_a[(k * NQ) / P];
            if (k == 0) begin : first_pe
                sw_pe #(.AW(AW), .HW(HW)) pe (
                    .clk(clk), .mclr(mclr_p),
                    .qnext(qry[1:0]), .en_next(en[0]), .tbase(tbase),
                    .vU_in(in_bv_r), .pU_in(in_bp_r), .zU_in(in_bz_r), .ch_nx(in_ref),
                    .vl_in(in_valid_r), .fsn(in_first),
                    .v_o(v_w[3:0]), .p_o(p_w[1:0]), .z_o(z_w[0]),
                    .ch_o(c_w[1:0]), .vl_o(vl_w[0]), .fs_o(fs_w[0]),
                    .tb_we(tb_we[0]), .tb_addr(tb_addr[AW-1:0]), .tb_data(tb_data[3:0]),
                    .h_max(h_max[HW-1:0]), .a_max(a_max[AW-1:0])
                );
            end else begin : next_pe
                sw_pe #(.AW(AW), .HW(HW)) pe (
                    .clk(clk), .mclr(mclr_p),
                    .qnext(qry[2*k +: 2]), .en_next(en[k]), .tbase(tbase),
                    .vU_in(v_w[4*(k-1) +: 4]), .pU_in(p_w[2*(k-1) +: 2]), .zU_in(z_w[k-1]),
                    .ch_nx(c_w[2*(k-1) +: 2]),
                    .vl_in(vl_w[k-1]), .fsn(fs_w[k-1]),
                    .v_o(v_w[4*k +: 4]), .p_o(p_w[2*k +: 2]), .z_o(z_w[k]),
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

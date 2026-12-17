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
    output out_valid,
    output [3:0] out_v,
    output [1:0] out_p,
    output [P-1:0] tb_we,
    output [AW*P-1:0] tb_addr,
    output [4*P-1:0] tb_data,
    output [HW*P-1:0] h_new,
    output [HW*P-1:0] h_max,
    output [AW*P-1:0] a_max
);

    wire [4*P-1:0] v_w;
    wire [2*P-1:0] p_w;
    wire [2*P-1:0] c_w;
    wire [P-1:0] vl_w;
    wire [P-1:0] fs_w;

    genvar k;
    generate
        for (k = 0; k < P; k = k + 1) begin : g
            if (k == 0) begin : first_pe
                sw_pe #(.AW(AW), .HW(HW), .QREG(0)) pe (
                    .clk(clk),
                    .mclr(mclr),
                    .qnext(qry[1:0]),
                    .en_next(en[0]),
                    .tbase(tbase),
                    .vU_in(in_bv),
                    .pU_in(in_bp),
                    .ch_in(in_ref),
                    .vl_in(in_valid),
                    .fs_in(in_first),
                    .v_o(v_w[3:0]),
                    .p_o(p_w[1:0]),
                    .ch_o(c_w[1:0]),
                    .vl_o(vl_w[0]),
                    .fs_o(fs_w[0]),
                    .tb_we(tb_we[0]),
                    .tb_addr(tb_addr[AW-1:0]),
                    .tb_data(tb_data[3:0]),
                    .h_new(h_new[HW-1:0]),
                    .h_max(h_max[HW-1:0]),
                    .a_max(a_max[AW-1:0])
                );
            end else begin : next_pe
                sw_pe #(.AW(AW), .HW(HW)) pe (
                    .clk(clk),
                    .mclr(mclr),
                    .qnext(qry[2*k +: 2]),
                    .en_next(en[k]),
                    .tbase(tbase),
                    .vU_in(v_w[4*(k-1) +: 4]),
                    .pU_in(p_w[2*(k-1) +: 2]),
                    .ch_in(c_w[2*(k-1) +: 2]),
                    .vl_in(vl_w[k-1]),
                    .fs_in(fs_w[k-1]),
                    .v_o(v_w[4*k +: 4]),
                    .p_o(p_w[2*k +: 2]),
                    .ch_o(c_w[2*k +: 2]),
                    .vl_o(vl_w[k]),
                    .fs_o(fs_w[k]),
                    .tb_we(tb_we[k]),
                    .tb_addr(tb_addr[AW*k +: AW]),
                    .tb_data(tb_data[4*k +: 4]),
                    .h_new(h_new[HW*k +: HW]),
                    .h_max(h_max[HW*k +: HW]),
                    .a_max(a_max[AW*k +: AW])
                );
            end
        end
    endgenerate

    assign out_valid = vl_w[P-1];
    assign out_v = v_w[4*(P-1) +: 4];
    assign out_p = p_w[2*(P-1) +: 2];

endmodule

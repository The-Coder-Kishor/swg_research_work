`timescale 1ns/1ps

module sw_unit #(
    parameter P = 25,
    parameter MAXN = 256,
    parameter MAXS = 8,
    parameter FD = 3,
    parameter ID = 0,
    parameter AIDW = 2,
    parameter RLY = 3,
    parameter REPS = 4,
    parameter MEM_URAM = 1,
    parameter WB = 128
) (
    input clk,
    input b_valid,
    input [AIDW-1:0] b_dest,
    input [WB-1:0] b_data,
    input res_grant,
    output bank_free,
    output res_v,
    output reg res_ov = 1'b0,
    output reg res_ol = 1'b0,
    output reg [31:0] res_ow = 32'd0
);

    localparam NSEG = 1;
    localparam I_HDR = 2'd0, I_Q = 2'd1, I_R = 2'd2, I_COMMIT = 2'd3;
    localparam RSH = $clog2(WB / 2);
    localparam RWW = $clog2(MAXN) - RSH;
    function [12:0] nrefw(input [12:0] nn);
        nrefw = (nn >> RSH) + (((nn & ((13'd1 << RSH) - 13'd1)) != 13'd0) ? 13'd1 : 13'd0);
    endfunction
    localparam SWW = (MAXS > 1) ? $clog2(MAXS) : 1;

    wire sel = b_valid && (b_dest == ID);

    reg [1:0] istate = I_HDR;
    reg [12:0] im = 13'd0, in_ = 13'd0, icnt = 13'd0, iS = 13'd0, iR = 13'd0, irows = 13'd0;
    reg [15:0] itag = 16'd0;

    reg ld_ref_we = 1'b0;
    reg [RWW-1:0] ld_ref_w = {RWW{1'b0}};
    reg [WB-1:0] ld_ref_word = {WB{1'b0}};
    // packed input (rtl_v12): header beat carries stripe 0 in [68 +: 2P];
    // each query beat after it carries stripes icnt ([0 +: 2P]) and icnt+1 ([2P +: 2P]).
    localparam HSW = (MAXS > 2) ? SWW - 1 : 1;
    reg ld_qe_we = 1'b0, ld_qo_we = 1'b0;
    reg [HSW-1:0] ld_qe_s = {HSW{1'b0}}, ld_qo_s = {HSW{1'b0}};
    reg [2*P-1:0] ld_qe_word = {2*P{1'b0}}, ld_qo_word = {2*P{1'b0}};
    wire [12:0] icnt1 = icnt + 13'd1;
    reg commit = 1'b0;
    reg [12:0] m_c = 13'd0, n_c = 13'd0, s_c = 13'd0, rows_c = 13'd0;

    reg [15:0] tq [0:3];
    reg [1:0] twp = 2'd0, trp = 2'd0;

    always @(posedge clk) begin
        ld_ref_we <= 1'b0;
        ld_qe_we <= 1'b0;
        ld_qo_we <= 1'b0;
        commit <= 1'b0;
        case (istate)
            I_HDR: begin
                if (sel) begin
                    im <= b_data[12:0];
                    in_ <= b_data[25:13];
                    itag <= b_data[41:26];
                    iS <= b_data[54:42];
                    irows <= b_data[67:55];
                    iR <= nrefw(b_data[25:13]);
                    ld_qe_we <= 1'b1;
                    ld_qe_s <= {HSW{1'b0}};
                    ld_qe_word <= b_data[68 +: 2*P];
                    if (b_data[54:42] == 13'd1) begin
                        icnt <= 13'd0;
                        istate <= I_R;
                    end else begin
                        icnt <= 13'd1;
                        istate <= I_Q;
                    end
                end
            end
            I_Q: begin
                if (sel) begin
                    // icnt is odd here: stripe icnt goes to the odd store, icnt+1 to the even store
                    ld_qo_we <= 1'b1;
                    ld_qo_s <= icnt[HSW:1];
                    ld_qo_word <= b_data[0 +: 2*P];
                    ld_qe_we <= (icnt1 < iS);
                    ld_qe_s <= icnt1[HSW:1];
                    ld_qe_word <= b_data[2*P +: 2*P];
                    if (icnt + 13'd2 >= iS) begin
                        icnt <= 13'd0;
                        istate <= I_R;
                    end else icnt <= icnt + 13'd2;
                end
            end
            I_R: begin
                if (sel) begin
                    ld_ref_we <= 1'b1;
                    ld_ref_w <= icnt[RWW-1:0];
                    ld_ref_word <= b_data;
                    if (icnt == iR - 13'd1) istate <= I_COMMIT;
                    else icnt <= icnt + 13'd1;
                end
            end
            I_COMMIT: begin
                commit <= 1'b1;
                m_c <= im;
                n_c <= in_;
                s_c <= iS;
                rows_c <= irows;
                tq[twp] <= itag;
                twp <= twp + 2'd1;
                istate <= I_HDR;
            end
        endcase
    end

    wire a_done, a_op_valid;
    wire [1:0] a_op_data;
    wire signed [15:0] a_score;
    wire [8:0] a_end_i, a_end_j;
    wire a_can_load;

    // The traceback ops travel from the array (far from the result buffer)
    // through RLY single-copy relay registers and two fan-out tiers (en_mid,
    // then one enable copy per sub-block of the shift register). LAT is the
    // delay from a_op_valid to the shift enable; the original design had 1.
    // Everything on the result side of the unit waits DN = LAT - 1 extra
    // cycles so the result is announced only after its last op has shifted
    // in: rv rises DN cycles later than before, and hp keeps hold asserted
    // in the gap between a_done and rv.
    localparam LAT = RLY + 2;
    // +2 over rtl10: the op store has a write stage and is read after rv
    localparam DN = LAT + 1;

    reg rv = 1'b0;
    reg hp = 1'b0;
    wire hold = rv | a_done | hp;

    nw_array #(.P(P), .MAXN(MAXN), .MAXS(MAXS), .FD(FD), .MEM_URAM(MEM_URAM), .WB(WB)) arr (
        .clk(clk),
        .ld_ref_we(ld_ref_we), .ld_ref_w(ld_ref_w), .ld_ref_word(ld_ref_word),
        .ld_qe_we(ld_qe_we), .ld_qe_s(ld_qe_s), .ld_qe_word(ld_qe_word),
        .ld_qo_we(ld_qo_we), .ld_qo_s(ld_qo_s), .ld_qo_word(ld_qo_word),
        .commit(commit), .m(m_c), .n(n_c), .s_in(s_c), .rows_in(rows_c), .hold(hold),
        .can_load(a_can_load), .bank_free(bank_free),
        .done(a_done), .op_valid(a_op_valid), .op_data(a_op_data), .score(a_score), .end_i(a_end_i), .end_j(a_end_j)
    );

    genvar i, l;

    // relay chain for op_valid / op_data
    wire [RLY:0] vw;
    wire [2*(RLY+1)-1:0] dw;
    assign vw[0] = a_op_valid;
    assign dw[0 +: 2] = a_op_data;
    generate
        for (i = 0; i < RLY; i = i + 1) begin : rly
            (* shreg_extract = "no", dont_touch = "true" *) reg v = 1'b0;
            (* shreg_extract = "no", dont_touch = "true" *) reg [1:0] d = 2'd0;
            always @(posedge clk) begin
                v <= vw[i];
                d <= dw[2*i +: 2];
            end
            assign vw[i+1] = v;
            assign dw[2*(i+1) +: 2] = d;
        end
    endgenerate

    // fan-out tier 1: one enable per 64-bit segment; data stage to match
    (* dont_touch = "true" *) reg [NSEG-1:0] en_mid = {NSEG{1'b0}};
    (* shreg_extract = "no", dont_touch = "true" *) reg [1:0] d_m = 2'd0;
    // fan-out tier 2: separate counter enable, data stage to match
    (* dont_touch = "true" *) reg en_cnt = 1'b0;
    (* shreg_extract = "no", dont_touch = "true" *) reg [1:0] d_q = 2'd0;
    always @(posedge clk) begin
        en_mid <= {NSEG{vw[RLY]}};
        d_m <= dw[2*RLY +: 2];
        en_cnt <= en_mid[0];
        d_q <= d_m;
    end

    reg [12:0] nops = 13'd0;
    reg [15:0] rtag = 16'd0;

    // Op store: 16 lanes of 2 bits x 32 words of LUTRAM. Op e goes to lane e%16, word e/16,
    // so no partial-word flush is needed. Replaces the 960-flip-flop shift register.
    reg [15:0] lane = 16'd1;
    reg [4:0] wa = 5'd0, a_r = 5'd0, ra = 5'd0;
    reg [15:0] we_r = 16'd0;
    reg [1:0] d_r = 2'd0;
    wire [31:0] rd;
    generate
        for (l = 0; l < 16; l = l + 1) begin : ln
            (* ram_style = "distributed" *) reg [1:0] m [0:31];
            always @(posedge clk) if (we_r[l]) m[a_r] <= d_r;
            assign rd[2*l +: 2] = m[ra];
        end
    endgenerate

    // a_done delayed by DN cycles (dd[DN-1] is a_done seen DN cycles later)
    reg [DN-1:0] dd = {DN{1'b0}};
    wire done_n = dd[DN-1];
    always @(posedge clk) dd <= {dd, a_done};

    // Result send: meta0, meta1, two idle cycles (the group computes alignment), then K op words
    localparam X_IDLE = 3'd0, X_M0 = 3'd1, X_M1 = 3'd2, X_G1 = 3'd3, X_G2 = 3'd4, X_D = 3'd5;
    reg [2:0] xs = X_IDLE;
    reg [4:0] kr = 5'd0, kl = 5'd0;
    reg send_end = 1'b0;

    always @(posedge clk) begin
        hp <= (hp | a_done) & ~done_n;
        we_r <= en_cnt ? lane : 16'd0;
        d_r <= d_q;
        a_r <= wa;
        if (en_cnt) begin
            lane <= {lane[14:0], lane[15]};
            if (lane[15]) wa <= wa + 5'd1;
        end
        if (send_end) begin
            rv <= 1'b0;
            nops <= 13'd0;
            lane <= 16'd1;
            wa <= 5'd0;
        end
        if (en_cnt) nops <= nops + 13'd1;
        if (done_n) rv <= 1'b1;
        if (a_done) begin
            rtag <= tq[trp];
            trp <= trp + 2'd1;
        end

        kr <= ({1'b0, nops[8:0]} + 10'd15) >> 4;
        kl <= kr - 5'd1;
        res_ov <= 1'b0;
        res_ol <= 1'b0;
        res_ow <= 32'd0;
        send_end <= 1'b0;
        case (xs)
            X_IDLE: if (res_grant) xs <= X_M0;
            X_M0: begin
                res_ov <= 1'b1;
                res_ow <= {a_score, rtag};
                xs <= X_M1;
            end
            X_M1: begin
                res_ov <= 1'b1;
                res_ow <= {1'b0, a_end_j, a_end_i, nops};
                if (kr == 5'd0) begin
                    res_ol <= 1'b1;
                    send_end <= 1'b1;
                    xs <= X_IDLE;
                end else xs <= X_G1;
            end
            X_G1: xs <= X_G2;
            X_G2: xs <= X_D;
            X_D: begin
                res_ov <= 1'b1;
                res_ow <= rd;
                if (ra == kl) begin
                    res_ol <= 1'b1;
                    send_end <= 1'b1;
                    ra <= 5'd0;
                    xs <= X_IDLE;
                end else ra <= ra + 5'd1;
            end
            default: xs <= X_IDLE;
        endcase
    end

    assign res_v = rv;

endmodule

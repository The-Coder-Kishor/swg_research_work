`timescale 1ns/1ps

module sw_unit #(
    parameter P = 25,
    parameter MAXN = 256,
    parameter MAXS = 8,
    parameter FD = 3,
    parameter ID = 0,
    parameter AIDW = 2,
    parameter RLY = 3,
    parameter REPS = 4
) (
    input clk,
    input b_valid,
    input [AIDW-1:0] b_dest,
    input [127:0] b_data,
    input res_ack,
    output bank_free,
    output res_v,
    output [(((2 * (MAXS * P + MAXN)) + 63) / 64 * 64) + 63 - 1:0] res_dat
);

    localparam OPSW = (((2 * (MAXS * P + MAXN)) + 63) / 64 * 64);
    localparam SEGW = 64;
    localparam NSEG = OPSW / SEGW;
    localparam I_HDR = 2'd0, I_Q = 2'd1, I_R = 2'd2, I_COMMIT = 2'd3;
    localparam RWW = $clog2(MAXN) - 6;
    localparam SWW = (MAXS > 1) ? $clog2(MAXS) : 1;

    wire sel = b_valid && (b_dest == ID);

    reg [1:0] istate = I_HDR;
    reg [12:0] im = 13'd0, in_ = 13'd0, icnt = 13'd0, iS = 13'd0, iR = 13'd0, irows = 13'd0;
    reg [15:0] itag = 16'd0;

    reg ld_ref_we = 1'b0;
    reg [RWW-1:0] ld_ref_w = {RWW{1'b0}};
    reg [127:0] ld_ref_word = 128'd0;
    reg ld_q_we = 1'b0;
    reg [SWW-1:0] ld_q_s = {SWW{1'b0}};
    reg [2*P-1:0] ld_q_word = {2*P{1'b0}};
    reg commit = 1'b0;
    reg [12:0] m_c = 13'd0, n_c = 13'd0, s_c = 13'd0, rows_c = 13'd0;

    reg [15:0] tq [0:3];
    reg [1:0] twp = 2'd0, trp = 2'd0;

    always @(posedge clk) begin
        ld_ref_we <= 1'b0;
        ld_q_we <= 1'b0;
        commit <= 1'b0;
        case (istate)
            I_HDR: begin
                if (sel) begin
                    im <= b_data[12:0];
                    in_ <= b_data[25:13];
                    itag <= b_data[41:26];
                    iS <= b_data[54:42];
                    irows <= b_data[67:55];
                    iR <= {6'd0, b_data[25:19]} + {12'd0, |b_data[18:13]};
                    icnt <= 13'd0;
                    istate <= I_Q;
                end
            end
            I_Q: begin
                if (sel) begin
                    ld_q_we <= 1'b1;
                    ld_q_s <= icnt[SWW-1:0];
                    ld_q_word <= b_data[2*P-1:0];
                    if (icnt == iS - 13'd1) begin
                        icnt <= 13'd0;
                        istate <= I_R;
                    end else icnt <= icnt + 13'd1;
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
    localparam DN = LAT - 1;
    localparam SUBW = (SEGW + REPS - 1) / REPS;

    reg rv = 1'b0;
    reg hp = 1'b0;
    wire hold = rv | a_done | hp;

    sw_array #(.P(P), .MAXN(MAXN), .MAXS(MAXS), .FD(FD)) arr (
        .clk(clk),
        .ld_ref_we(ld_ref_we), .ld_ref_w(ld_ref_w), .ld_ref_word(ld_ref_word),
        .ld_q_we(ld_q_we), .ld_q_s(ld_q_s), .ld_q_word(ld_q_word),
        .commit(commit), .m(m_c), .n(n_c), .s_in(s_c), .rows_in(rows_c), .hold(hold),
        .can_load(a_can_load), .bank_free(bank_free),
        .done(a_done), .op_valid(a_op_valid), .op_data(a_op_data), .score(a_score), .end_i(a_end_i), .end_j(a_end_j)
    );

    genvar i, sg, rr;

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
    wire [OPSW-1:0] opbuf;

    // fan-out tier 2 (continued): one enable copy per sub-block of each segment
    generate
        for (sg = 0; sg < NSEG; sg = sg + 1) begin : seg
            wire [1:0] incoming;
            wire [SEGW-1:0] r_w;
            if (sg == NSEG - 1) begin : top
                assign incoming = d_q;
            end else begin : mid
                assign incoming = opbuf[(sg + 1) * SEGW +: 2];
            end
            wire [SEGW-1:0] nxt = {incoming, r_w[SEGW-1:2]};
            for (rr = 0; rr < REPS; rr = rr + 1) begin : sub
                localparam LO = rr * SUBW;
                localparam HI = (LO + SUBW < SEGW) ? (LO + SUBW) : SEGW;
                if (LO < SEGW) begin : used
                    localparam WID = HI - LO;
                    (* dont_touch = "true" *) reg en = 1'b0;
                    reg [WID-1:0] r = {WID{1'b0}};
                    always @(posedge clk) begin
                        en <= en_mid[sg];
                        if (en) r <= nxt[LO +: WID];
                    end
                    assign r_w[LO +: WID] = r;
                end
            end
            assign opbuf[sg * SEGW +: SEGW] = r_w;
        end
    endgenerate

    // a_done delayed by DN cycles (dd[DN-1] is a_done seen DN cycles later)
    reg [DN-1:0] dd = {DN{1'b0}};
    wire done_n = dd[DN-1];
    always @(posedge clk) dd <= {dd, a_done};

    always @(posedge clk) begin
        hp <= (hp | a_done) & ~done_n;
        if (res_ack) begin
            rv <= 1'b0;
            nops <= 13'd0;
        end
        if (en_cnt) nops <= nops + 13'd1;
        if (done_n) rv <= 1'b1;
        if (a_done) begin
            rtag <= tq[trp];
            trp <= trp + 2'd1;
        end
    end

    assign res_v = rv;
    assign res_dat = {a_end_j, a_end_i, opbuf, nops, a_score, rtag};

endmodule

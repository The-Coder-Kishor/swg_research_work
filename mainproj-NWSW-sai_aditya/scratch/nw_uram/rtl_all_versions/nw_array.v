`timescale 1ns/1ps

`ifdef SW_MEM_BRAM
`define SW_MEM_DEF 0
`else
`define SW_MEM_DEF 1
`endif

// NW (global, affine, full traceback) array on the SW URAM framework.
// Same ports as sw_array so sw_unit / sw_top / the host are unchanged
// (end_i / end_j report the corner (m, n)).
//  - PE chain: nw_chain (NW v4 short-loop PE, no clamp, no best-score tracking)
//  - boundary: first column u00 per stripe, top row difference values as in nw_array3
//  - score: sum of the tap values of the last stripe minus (m + 2)  (as in tb_nw_chain)
//  - traceback memory: one 4P-bit URAM word per column, as in sw_array
//  - walker: starts at (m, n), emits boundary gaps when i or j reaches 0 (as nw_array3)
module nw_array #(
    parameter P = 25,
    parameter MAXN = 256,
    parameter MAXS = 8,
    parameter FD = 3,
    parameter HW = 9,
    parameter MEM_URAM = `SW_MEM_DEF,
    parameter WB = 128
) (
    input clk,
    input ld_ref_we,
    input [($clog2(MAXN) - $clog2(WB / 2))-1:0] ld_ref_w,
    input [WB-1:0] ld_ref_word,
    input ld_qe_we,
    input [((MAXS > 2) ? $clog2(MAXS) - 1 : 1)-1:0] ld_qe_s,
    input [2*P-1:0] ld_qe_word,
    input ld_qo_we,
    input [((MAXS > 2) ? $clog2(MAXS) - 1 : 1)-1:0] ld_qo_s,
    input [2*P-1:0] ld_qo_word,
    input commit,
    input [12:0] m,
    input [12:0] n,
    input [12:0] s_in,
    input [12:0] rows_in,
    input hold,
    output can_load,
    output reg bank_free = 1'b0,
    output reg done = 1'b0,
    output reg op_valid = 1'b0,
    output reg [1:0] op_data = 2'd0,
    output reg signed [15:0] score = 16'sd0,
    output reg [8:0] end_i = 9'd0,
    output reg [8:0] end_j = 9'd0
);

    localparam KW = (P > 1) ? $clog2(P) : 1;
    localparam NW = $clog2(MAXN);
    localparam RSH = $clog2(WB / 2);
    localparam WW = NW - RSH;
    localparam SWW = (MAXS > 1) ? $clog2(MAXS) : 1;
    localparam AW = $clog2(MAXS * MAXN);

    localparam C_IDLE = 2'd0, C_RUN = 2'd1, C_DRAIN = 2'd2;
    // fast walker states: one traceback step per 2 cycles (the old walker took 4)
    localparam W_IDLE = 3'd0, W_LOAD = 3'd1, W_RUN = 3'd2, W_EDGE = 3'd3, W_FIN = 3'd4;
    localparam RLAT = 2;                    // read latency from raddr to the read word (URAM uses its output register)

    reg [1:0] cstate = C_IDLE;
    reg [2:0] tstate = W_IDLE;

    reg [WB-1:0] refw [0:(2 << WW)-1];
    localparam HSW = (MAXS > 2) ? SWW - 1 : 1;
    reg [2*P-1:0] qe [0:(2 << HSW)-1];
    reg [2*P-1:0] qo [0:(2 << HSW)-1];
    reg [5:0] fifo [0:MAXN-1];

    reg lb = 1'b0, cb = 1'b0, wb = 1'b0, rb = 1'b0;
    reg [1:0] in_sent = 2'b00, in_taken = 2'b00;
    reg [1:0] tb_prod = 2'b00, tb_cons = 2'b00;
    reg [12:0] jm [0:1];
    reg [12:0] jn [0:1];
    reg [12:0] jS [0:1];
    reg [12:0] jrows [0:1];
    reg [12:0] tm [0:1];
    reg [12:0] tn [0:1];
    reg [12:0] trows [0:1];
    reg [AW-1:0] tsb [0:1];
    reg signed [15:0] tscore [0:1];

    assign can_load = (in_sent[lb] == in_taken[lb]);

    reg [2*P-1:0] qry = {2*P{1'b0}};
    reg [3:0] u00 = 4'b1111;
    reg [KW-1:0] tap_k = {KW{1'b0}};
    reg [AW-1:0] tbase = {AW{1'b0}};
    reg in_valid = 1'b0;
    reg in_ls = 1'b0;
    reg in_first = 1'b0;
    reg fs_d = 1'b0;
    reg [1:0] ref_q = 2'd0;
    reg [5:0] fifo_q = 6'd0;

    reg [12:0] m_r = 13'd0, n_r = 13'd0, S = 13'd0, rows_last = 13'd0, G = 13'd0;
    reg [12:0] cnt = 13'd0, sidx = 13'd0, dcnt = 13'd0;
    reg [AW:0] tb_acc = {(AW+1){1'b0}};
    reg [12:0] wptr = 13'd0;
    reg signed [15:0] acc = 16'sd0;

    reg [12:0] ti = 13'd0, tj = 13'd0, tn_l = 13'd0;
    (* extract_reset = "no" *) reg [KW-1:0] krow = {KW{1'b0}};
    (* extract_reset = "no" *) reg [KW-1:0] krm1 = {KW{1'b0}};          // krow - 1, kept in a register (timing)
    reg [AW-1:0] sbase = {AW{1'b0}};
    reg [AW:0] raddr = {(AW+1){1'b0}};
    reg [1:0] st = 2'd0;
    // fast walker: word of the current column, bits of the current cell, tagged reads
    reg [4*P-1:0] cw = {(4*P){1'b0}};
    reg [3:0] b = 4'd0;
    reg ep = 1'b0;                          // epoch: flips at every (re)load so stale reads never match
    reg [1:0] ld = 2'd0;
    reg [12:0] ldcol = 13'd0;
    reg [12:0] ldt = 13'd0;                 // ldcol + 1 (tags hold column + 1)
    reg [13:0] ratag = 14'd0, rdtag1 = 14'd0, rdtag2 = 14'd0;
    wire [13:0] rdtag = (RLAT == 1) ? rdtag1 : rdtag2;
    always @(posedge clk) begin
        rdtag1 <= ratag;
        rdtag2 <= rdtag1;
    end
    reg signed [15:0] score_r = 16'sd0;

    // drain overlap: a new pair may start while the previous one is still draining, except one with a single
    // stripe (its taps would come before the old ones are collected)
    reg pend = 1'b0;
    reg [12:0] dtim = 13'd0, pm = 13'd0, pn = 13'd0, prows = 13'd0;
    reg [AW-1:0] ptsb = {AW{1'b0}};
    reg pwb = 1'b0;
    reg bk_in = 1'b0;
    reg [P-1:0] bks = {P{1'b0}};         // bank bit of each written column, delayed like the PE writes
    always @(posedge clk) bks <= {bks[P-2:0], bk_in};
    wire do_start = (cstate == C_IDLE) && (in_sent[cb] != in_taken[cb]) && (tb_prod[wb] == tb_cons[wb]) && (!pend || (jS[cb] != 13'd1 && n_r >= P + FD));
    wire out_valid, out_ls;
    wire [3:0] out_v;
    wire [1:0] out_p;
    wire tap_valid;
    wire [3:0] tap_v;
    wire [P-1:0] tb_we;
    wire [AW*P-1:0] tb_addr;
    wire [4*P-1:0] tb_data;
    wire [4*P-1:0] rd_flat;
    wire [4*P-1:0] rdw;                     // read word, RLAT cycles after raddr

    wire [3:0] bv_sel = fs_d ? (in_first ? 4'b1101 : 4'b1111) : fifo_q[3:0];
    wire [1:0] bp_sel = fs_d ? 2'd0 : fifo_q[5:4];

    nw_chain #(.P(P), .AW(AW), .KWC(KW)) chain (
        .clk(clk), .qry(qry), .tap_k(tap_k), .u00(u00), .tbase(tbase),
        .in_valid(in_valid), .in_ls(in_ls), .in_first(in_first), .in_ref(ref_q), .in_bv(bv_sel), .in_bp(bp_sel),
        .tap_valid(tap_valid), .tap_v(tap_v), .out_valid(out_valid), .out_ls(out_ls), .out_v(out_v), .out_p(out_p),
        .tb_we(tb_we), .tb_addr(tb_addr), .tb_data(tb_data)
    );

    genvar k;
    generate
        if (MEM_URAM) begin : uram
            // One 4P-bit wide memory per array. PE k writes column j at cycle t0 + j + k;
            // delaying PE k by P-1-k cycles lines every PE up with the last PE, so one
            // address and one write enable serve the whole word.
            wire [4*P-1:0] al_data;
            for (k = 0; k < P; k = k + 1) begin : dly
                localparam D = P - 1 - k;
                if (D == 0) begin : d0
                    assign al_data[4*k +: 4] = tb_data[4*k +: 4];
                end else begin : dn
                    reg [3:0] sh [0:D-1];
                    integer ii;
                    always @(posedge clk) begin
                        sh[0] <= tb_data[4*k +: 4];
                        for (ii = 1; ii < D; ii = ii + 1) sh[ii] <= sh[ii-1];
                    end
                    assign al_data[4*k +: 4] = sh[D-1];
                end
            end

            reg [P-2:0] we_sh = {(P-1){1'b0}};
            always @(posedge clk) we_sh <= {we_sh[P-3:0], tb_we[0]};

            reg [4*P-1:0] wr_d = {(4*P){1'b0}};
            reg [AW:0] wr_a = {(AW+1){1'b0}};
            reg wr_e = 1'b0;
            always @(posedge clk) begin
                wr_d <= al_data;
                wr_a <= {bks[P-1], tb_addr[AW*(P-1) +: AW]};
                wr_e <= we_sh[P-2];
            end

            (* ram_style = "ultra" *) reg [4*P-1:0] ram [0:(2 << AW) - 1];
            reg [4*P-1:0] rd = {(4*P){1'b0}};
            reg [4*P-1:0] rd2 = {(4*P){1'b0}};
            always @(posedge clk) begin
                if (wr_e) ram[wr_a] <= wr_d;
                rd <= ram[raddr];
                rd2 <= rd;
            end
            assign rd_flat = {(4*P){1'b0}};
            assign rdw = rd2;
        end else begin : bram
            for (k = 0; k < P; k = k + 1) begin : mem
                (* ram_style = "block" *) reg [3:0] ram [0:(2 << AW) - 1];
                reg [3:0] rd = 4'd0;
                reg [3:0] rd2 = 4'd0;
                always @(posedge clk) begin
                    if (tb_we[k]) ram[{bks[k], tb_addr[AW*k +: AW]}] <= tb_data[4*k +: 4];
                    rd <= ram[raddr];
                    rd2 <= rd;
                end
                assign rd_flat[4*k +: 4] = rd2;
            end
            assign rdw = rd_flat;
        end
    endgenerate

    always @(posedge clk) begin
        if (ld_ref_we) refw[{lb, ld_ref_w}] <= ld_ref_word;
        if (ld_qe_we) qe[{lb, ld_qe_s}] <= ld_qe_word;
        if (ld_qo_we) qo[{lb, ld_qo_s}] <= ld_qo_word;
        if (commit) begin
            jm[lb] <= m;
            jn[lb] <= n;
            jS[lb] <= s_in;
            jrows[lb] <= rows_in;
            in_sent[lb] <= ~in_sent[lb];
            lb <= ~lb;
        end
    end

    reg [WB-1:0] rw_tmp;
    always @(posedge clk) begin
        rw_tmp = refw[{cb, cnt[NW-1:RSH]}];
        ref_q <= rw_tmp[2*cnt[RSH-1:0] +: 2];
        fifo_q <= fifo[cnt[NW-1:0]];
        // outputs of the last stripe are never read back, so they are not stored: the previous pair's
        // trailing outputs then cannot disturb the FIFO of a pair that has already started
        if (do_start) begin
            wptr <= 13'd0;
        end else if (out_valid && !out_ls) begin
            fifo[wptr[NW-1:0]] <= {out_p, out_v};
            if (wptr == n_r - 13'd1) wptr <= 13'd0; else wptr <= wptr + 13'd1;
        end
    end

    // cycles from the last input column of a pair until its last tap has been added to acc
    localparam DRN = P + 5;

    always @(posedge clk) begin
        bank_free <= 1'b0;
        case (cstate)
            C_IDLE: begin
                in_valid <= 1'b0;
                in_ls <= 1'b0;
                in_first <= 1'b0;
                if (do_start) begin
                    m_r <= jm[cb];
                    n_r <= jn[cb];
                    S <= jS[cb];
                    rows_last <= jrows[cb];
                    G <= (jn[cb] > P + FD) ? jn[cb] : P + FD;
                    cnt <= 13'd0;
                    sidx <= 13'd0;
                    tb_acc <= {(AW+1){1'b0}};
                    cstate <= C_RUN;
                end
            end
            C_RUN: begin
                in_valid <= (cnt < n_r);
                in_ls <= (cnt < n_r) && (sidx == S - 13'd1);
                in_first <= (cnt == 13'd0);
                fs_d <= (sidx == 13'd0);
                bk_in <= wb;
                if (cnt == 13'd0) begin
                    tbase <= tb_acc[AW-1:0];
                    tb_acc <= tb_acc + n_r;
                    qry <= sidx[0] ? qo[{cb, sidx[HSW:1]}] : qe[{cb, sidx[HSW:1]}];
                    // only the last stripe uses the tap; updating it earlier could disturb the previous
                    // pair's taps that are still arriving
                    if (sidx == S - 13'd1) tap_k <= rows_last[KW-1:0] - 1'b1;
                    u00 <= (sidx == 13'd0) ? 4'b1101 : 4'b1111;
                end
                if (cnt == G - 13'd1) begin
                    cnt <= 13'd0;
                    if (sidx == S - 13'd1) begin
                        // last input column of this pair is on its way in: hand the pair to the drain
                        // timer, flip the traceback write bank and go straight back to idle
                        cstate <= C_IDLE;
                        in_taken[cb] <= ~in_taken[cb];
                        cb <= ~cb;
                        bank_free <= 1'b1;
                        pend <= 1'b1;
                        dtim <= DRN;
                        pm <= m_r;
                        pn <= n_r;
                        prows <= rows_last;
                        ptsb <= tb_acc[AW-1:0] - n_r[AW-1:0];
                        pwb <= wb;
                        wb <= ~wb;
                    end else sidx <= sidx + 13'd1;
                end else cnt <= cnt + 13'd1;
            end
            default: cstate <= C_IDLE;
        endcase
        // score accumulation (one pair's taps at a time)
        if (tap_valid) acc <= acc + {{12{tap_v[3]}}, tap_v};
        // drain timer: when it expires the last tap of the pending pair is in acc
        if (pend) begin
            if (dtim == 13'd0) begin
                tm[pwb] <= pm;
                tn[pwb] <= pn;
                trows[pwb] <= prows;
                tsb[pwb] <= ptsb;
                tscore[pwb] <= acc - (pm + 13'd2);
                tb_prod[pwb] <= ~tb_prod[pwb];
                acc <= 16'sd0;
                pend <= 1'b0;
            end else dtim <= dtim - 13'd1;
        end
    end

    // ---------------------------------------------------------------------
    // Fast traceback walker: one step per 2 cycles (M/E) or per cycle (F).
    // Holds the word of the current column (cw) and the 4 bits of the current
    // cell (b). The word of the next column is the read register (rdw), kept
    // by holding raddr; every read carries a tag {epoch, column} so a stale
    // read is never taken for the wanted one.
    // ---------------------------------------------------------------------
    wire [1:0] est = (st == 2'd0) ? b[1:0] : st;
    wire is_e = (est == 2'd1);
    wire is_f = (est == 2'd2);
    wire [12:0] ti_n = is_e ? ti : ti - 13'd1;
    wire [12:0] tj_n = is_f ? tj : tj - 13'd1;
    wire bnd = (is_e ? (ti == 13'd0) : (ti == 13'd1)) || (is_f ? (tj == 13'd0) : (tj == 13'd1));
    wire cross = (krow == {KW{1'b0}}) && !is_e && !bnd;
    wire [KW-1:0] krow_m1 = krm1;
    wire [KW-1:0] k_n = is_e ? krow : krow_m1;
    // reads are tagged {epoch, column + 1}: the word of column tj-1 carries tag {ep, tj}
    wire [13:0] want_tag = {ep, tj};
    wire rd_ok = (rdtag == want_tag);
    wire [3:0] rb_k = rdw[4*krow +: 4];
    wire [3:0] rb_km = rdw[4*krm1 +: 4];
    wire ld_hit = (rdtag == {ep, ldt});
    reg [12:0] n_r_t = 13'd0;               // n of the pair being walked
    wire [AW-1:0] sb_nxt = sbase - n_r_t[AW-1:0];
    wire [12:0] ld_a = is_f ? tj : tj - 13'd1;   // column of the first word after a stripe crossing

    function [AW-1:0] col_addr(input [AW-1:0] base, input [12:0] col);
        col_addr = base + col[AW-1:0] - 1'b1;
    endfunction

    // cw load enable kept short: loading on a boundary or crossing step is harmless (both go
    // through W_EDGE / W_LOAD, which do not use cw or reload it)
    always @(posedge clk) begin
        if ((tstate == W_RUN && !is_f && rd_ok) || (tstate == W_LOAD && ld == 2'd1 && ld_hit)) cw <= rdw;
    end

    always @(posedge clk) begin
        done <= 1'b0;
        op_valid <= 1'b0;
        case (tstate)
            W_IDLE: begin
                if ((tb_prod[rb] != tb_cons[rb]) && !hold) begin
                    ti <= tm[rb];
                    tj <= tn[rb];
                    n_r_t <= tn[rb];
                    krow <= trows[rb][KW-1:0] - 1'b1;
                    krm1 <= trows[rb][KW-1:0] - 2'd2;
                    sbase <= tsb[rb];
                    score_r <= tscore[rb];
                    end_i <= tm[rb][8:0];
                    end_j <= tn[rb][8:0];
                    st <= 2'd0;
                    ep <= ~ep;
                    ldcol <= tn[rb];
                    ldt <= tn[rb] + 13'd1;
                    raddr <= {rb, col_addr(tsb[rb], tn[rb])};
                    ratag <= {~ep, tn[rb] + 13'd1};
                    ld <= 2'd0;
                    tstate <= W_LOAD;
                end
            end
            W_LOAD: begin
                case (ld)
                    2'd0: begin
                        if (ldcol >= 13'd2) begin
                            raddr <= {rb, col_addr(sbase, ldcol - 13'd1)};
                            ratag <= {ep, ldcol};
                        end
                        ld <= 2'd1;
                    end
                    2'd1: begin
                        if (ld_hit) begin
                            b <= rb_k;
                            if (ldcol >= 13'd2) ld <= 2'd2; else tstate <= W_RUN;
                        end
                    end
                    default: begin
                        if (rdtag == {ep, ldcol}) tstate <= W_RUN;
                    end
                endcase
            end
            W_RUN: begin
                if (bnd) begin
                    op_valid <= 1'b1;
                    op_data <= est;
                    ti <= ti_n;
                    tj <= tj_n;
                    st <= (est == 2'd1) ? (b[2] ? 2'd1 : 2'd0) : (est == 2'd2) ? (b[3] ? 2'd2 : 2'd0) : 2'd0;
                    tstate <= W_EDGE;
                end else if (cross) begin
                    // k == 0 and the step goes to the previous stripe: reload both words
                    op_valid <= 1'b1;
                    op_data <= est;
                    ti <= ti_n;
                    tj <= tj_n;
                    st <= (est == 2'd2) ? (b[3] ? 2'd2 : 2'd0) : 2'd0;
                    krow <= P - 1;
                    krm1 <= P - 2;
                    sbase <= sb_nxt;
                    ep <= ~ep;
                    ldcol <= ld_a;
                    ldt <= is_f ? tj + 13'd1 : tj;
                    raddr <= {rb, col_addr(sb_nxt, ld_a)};
                    ratag <= {~ep, is_f ? tj + 13'd1 : tj};
                    ld <= 2'd0;
                    tstate <= W_LOAD;
                end else if (is_f) begin
                    // same column, one row up: the word is already held
                    op_valid <= 1'b1;
                    op_data <= 2'd2;
                    ti <= ti_n;
                    krow <= krow_m1;
                    krm1 <= krm1 - 1'b1;
                    st <= b[3] ? 2'd2 : 2'd0;
                    b <= cw[4*krow_m1 +: 4];
                end else if (rd_ok) begin
                    // M or E: move into the next column, whose word is in the read register
                    op_valid <= 1'b1;
                    op_data <= (est == 2'd1) ? 2'd1 : 2'd0;
                    ti <= ti_n;
                    tj <= tj_n;
                    krow <= k_n;
                    krm1 <= is_e ? krm1 : krm1 - 1'b1;
                    st <= is_e ? (b[2] ? 2'd1 : 2'd0) : 2'd0;
                    b <= is_e ? rb_k : rb_km;
                    if (tj >= 13'd3) begin
                        raddr <= {rb, col_addr(sbase, tj - 13'd2)};
                        ratag <= {ep, tj - 13'd1};
                    end
                end
                // otherwise: wait for the word of column tj-1 to arrive (it was requested earlier)
            end
            W_EDGE: begin
                if (ti == 13'd0 && tj == 13'd0) begin
                    tstate <= W_FIN;
                end else if (ti == 13'd0) begin
                    op_valid <= 1'b1;
                    op_data <= 2'd1;
                    tj <= tj - 13'd1;
                end else begin
                    op_valid <= 1'b1;
                    op_data <= 2'd2;
                    ti <= ti - 13'd1;
                end
            end
            W_FIN: begin
                done <= 1'b1;
                score <= score_r;
                tb_cons[rb] <= ~tb_cons[rb];
                rb <= ~rb;
                tstate <= W_IDLE;
            end
            default: tstate <= W_IDLE;
        endcase
    end

endmodule

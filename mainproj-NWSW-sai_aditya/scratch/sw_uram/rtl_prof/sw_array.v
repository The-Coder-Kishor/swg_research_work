`timescale 1ns/1ps

`ifdef SW_MEM_BRAM
`define SW_MEM_DEF 0
`else
`define SW_MEM_DEF 1
`endif

module sw_array #(
    parameter P = 25,
    parameter MAXN = 256,
    parameter MAXS = 8,
    parameter FD = 3,
    parameter HW = 9,
    parameter MEM_URAM = `SW_MEM_DEF
) (
    input clk,
    input ld_ref_we,
    input [$clog2(MAXN)-7:0] ld_ref_w,
    input [127:0] ld_ref_word,
    // packed input (rtl_v12): even and odd query stripes have their own write port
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
    localparam WW = NW - 6;
    localparam SWW = (MAXS > 1) ? $clog2(MAXS) : 1;
    localparam AW = $clog2(MAXS * MAXN);

    localparam C_IDLE = 2'd0, C_RUN = 2'd1, C_DRAIN = 2'd2;
    localparam T_IDLE = 3'd0, T_ISSUE = 3'd1, T_WAIT = 3'd2, T_USE = 3'd3, T_FIN = 3'd4, T_WAIT2 = 3'd5, T_PREP = 3'd6;

    reg [1:0] cstate = C_IDLE;
    reg [2:0] tstate = T_IDLE;

    reg [127:0] refw [0:(2 << WW)-1];
    localparam HSW = (MAXS > 2) ? SWW - 1 : 1;
    reg [2*P-1:0] qe [0:(2 << HSW)-1];
    reg [2*P-1:0] qo [0:(2 << HSW)-1];
    reg [6:0] fifo [0:MAXN-1];

    reg lb = 1'b0, cb = 1'b0, wb = 1'b0, rb = 1'b0;
    reg [1:0] in_sent = 2'b00, in_taken = 2'b00;
    reg [1:0] tb_prod = 2'b00, tb_cons = 2'b00;
    reg [12:0] jm [0:1];
    reg [12:0] jn [0:1];
    reg [12:0] jS [0:1];
    reg [12:0] jrows [0:1];
    reg [12:0] tn [0:1];
    reg [HW-1:0] tbh [0:1];
    reg [AW-1:0] tba [0:1];
    reg [KW-1:0] tbk [0:1];

    assign can_load = (in_sent[lb] == in_taken[lb]);

    reg [2*P-1:0] qry = {2*P{1'b0}};
    reg [P-1:0] en = {P{1'b0}};
    reg [AW-1:0] tbase = {AW{1'b0}};
    reg in_valid = 1'b0;
    reg in_first = 1'b0;
    reg fs_d = 1'b0;
    reg mclr = 1'b0;
    reg [1:0] ref_q = 2'd0;
    reg [6:0] fifo_q = 7'd0;

    reg [12:0] m_r = 13'd0, n_r = 13'd0, S = 13'd0, rows_last = 13'd0, G = 13'd0;
    reg [12:0] cnt = 13'd0, sidx = 13'd0, dcnt = 13'd0;
    reg [AW:0] tb_acc = {(AW+1){1'b0}};
    reg [12:0] wptr = 13'd0;

    reg [HW-1:0] best_h = {HW{1'b0}};
    reg [AW-1:0] best_a = {AW{1'b0}};
    reg [KW-1:0] best_k = {KW{1'b0}};
    reg [HW-1:0] sel_h = {HW{1'b0}};
    reg [AW-1:0] sel_a = {AW{1'b0}};
    reg [KW-1:0] sel_k = {KW{1'b0}};
    reg sel_v = 1'b0;

    reg [12:0] ti = 13'd0, tj = 13'd0, tn_l = 13'd0;
    reg [KW-1:0] krow = {KW{1'b0}}, rsel = {KW{1'b0}};
    reg [AW-1:0] sbase = {AW{1'b0}};
    reg [AW-1:0] a_w = {AW{1'b0}};
    reg [AW:0] raddr = {(AW+1){1'b0}};
    reg [1:0] st = 2'd0;
    reg signed [15:0] score_r = 16'sd0;
    reg signed [15:0] tscore [0:1];

    wire do_start = (cstate == C_IDLE) && (in_sent[cb] != in_taken[cb]) && (tb_prod[wb] == tb_cons[wb]);
    wire out_valid;
    wire [3:0] out_v;
    wire [1:0] out_p;
    wire out_z;
    wire [P-1:0] tb_we;
    wire [AW*P-1:0] tb_addr;
    wire [4*P-1:0] tb_data;
    wire [4*P-1:0] rd_flat;
    wire [3:0] bits_m;
    wire [HW*P-1:0] h_max_w;
    wire [AW*P-1:0] a_max_w;

    wire [3:0] bv_sel = fs_d ? 4'b0000 : fifo_q[3:0];
    wire [1:0] bp_sel = fs_d ? 2'd0 : fifo_q[5:4];
    wire bz_sel = fs_d ? 1'b1 : fifo_q[6];

    sw_chain #(.P(P), .AW(AW), .HW(HW)) chain (
        .clk(clk), .mclr(mclr), .qry(qry), .en(en), .tbase(tbase),
        .in_valid(in_valid), .in_first(in_first), .in_ref(ref_q), .in_bv(bv_sel), .in_bp(bp_sel), .in_bz(bz_sel),
        .out_valid(out_valid), .out_v(out_v), .out_p(out_p), .out_z(out_z),
        .tb_we(tb_we), .tb_addr(tb_addr), .tb_data(tb_data),
        .h_max(h_max_w), .a_max(a_max_w)
    );

    genvar k;
    generate
        if (MEM_URAM) begin : uram
            // One 4P-bit wide memory per array, 2 URAM288 for P = 25.
            // PE k writes column j at cycle t0 + j + k. Delaying PE k by
            // P-1-k cycles lines every PE up with the last PE, so one
            // address and one write enable serve the whole word. The last
            // PE's address is the address of column j for every PE.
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
                wr_a <= {wb, tb_addr[AW*(P-1) +: AW]};
                wr_e <= we_sh[P-2];
            end

            (* ram_style = "ultra" *) reg [4*P-1:0] ram [0:(2 << AW) - 1];
            reg [4*P-1:0] rd = {(4*P){1'b0}};
            reg [3:0] bits_r = 4'd0;
            always @(posedge clk) begin
                if (wr_e) ram[wr_a] <= wr_d;
                rd <= ram[raddr];
                bits_r <= rd[4*rsel +: 4];
            end
            assign rd_flat = {(4*P){1'b0}};
            assign bits_m = bits_r;
        end else begin : bram
            for (k = 0; k < P; k = k + 1) begin : mem
                (* ram_style = "block" *) reg [3:0] ram [0:(2 << AW) - 1];
                reg [3:0] rd = 4'd0;
                reg [3:0] rd2 = 4'd0;
                always @(posedge clk) begin
                    if (tb_we[k]) ram[{wb, tb_addr[AW*k +: AW]}] <= tb_data[4*k +: 4];
                    rd <= ram[raddr];
                    rd2 <= rd;
                end
                assign rd_flat[4*k +: 4] = rd2;
            end
            assign bits_m = rd_flat[4*rsel +: 4];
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

    reg [127:0] rw_tmp;
    always @(posedge clk) begin
        rw_tmp = refw[{cb, cnt[NW-1:6]}];
        ref_q <= rw_tmp[2*cnt[5:0] +: 2];
        fifo_q <= fifo[cnt[NW-1:0]];
        if (do_start) begin
            wptr <= 13'd0;
        end else if (out_valid) begin
            fifo[wptr[NW-1:0]] <= {out_z, out_p, out_v};
            if (wptr == n_r - 13'd1) wptr <= 13'd0; else wptr <= wptr + 13'd1;
        end
    end

    localparam SOFF = 4;
    localparam DRN = P + 7;
    wire [KW-1:0] scan_k = dcnt[KW-1:0] - SOFF;

    always @(posedge clk) begin
        sel_v <= 1'b0;
        if (cstate == C_DRAIN) begin
            if (dcnt == 13'd0) begin
                best_h <= {HW{1'b0}};
                best_a <= {AW{1'b0}};
                best_k <= {KW{1'b0}};
            end
            if (dcnt >= SOFF && dcnt <= P + SOFF - 1) begin
                sel_h <= h_max_w[HW*scan_k +: HW];
                sel_a <= a_max_w[AW*scan_k +: AW];
                sel_k <= scan_k;
                sel_v <= 1'b1;
            end
        end
        if (sel_v) begin
            if (sel_h > best_h || (sel_h == best_h && sel_a < best_a)) begin
                best_h <= sel_h;
                best_a <= sel_a;
                best_k <= sel_k;
            end
        end
    end

    integer kk;
    reg [P-1:0] en_tmp;

    always @(posedge clk) begin
        bank_free <= 1'b0;
        mclr <= do_start;
        case (cstate)
            C_IDLE: begin
                in_valid <= 1'b0;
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
                in_first <= (cnt == 13'd0);
                fs_d <= (sidx == 13'd0);
                if (cnt == 13'd0) begin
                    tbase <= tb_acc[AW-1:0];
                    tb_acc <= tb_acc + n_r;
                    qry <= sidx[0] ? qo[{cb, sidx[HSW:1]}] : qe[{cb, sidx[HSW:1]}];
                    for (kk = 0; kk < P; kk = kk + 1)
                        en_tmp[kk] = (sidx != S - 13'd1) ? 1'b1 : (kk < rows_last);
                    en <= en_tmp;
                end
                if (cnt == G - 13'd1) begin
                    cnt <= 13'd0;
                    if (sidx == S - 13'd1) begin
                        cstate <= C_DRAIN;
                        dcnt <= 13'd0;
                        in_taken[cb] <= ~in_taken[cb];
                        cb <= ~cb;
                        bank_free <= 1'b1;
                    end else sidx <= sidx + 13'd1;
                end else cnt <= cnt + 13'd1;
            end
            C_DRAIN: begin
                in_valid <= 1'b0;
                in_first <= 1'b0;
                dcnt <= dcnt + 13'd1;
                if (dcnt == DRN) begin
                    tn[wb] <= n_r;
                    tbh[wb] <= best_h;
                    tba[wb] <= best_a;
                    tbk[wb] <= best_k;
                    tscore[wb] <= $signed({{(16-HW){1'b0}}, best_h});
                    tb_prod[wb] <= ~tb_prod[wb];
                    wb <= ~wb;
                    cstate <= C_IDLE;
                end
            end
            default: cstate <= C_IDLE;
        endcase
    end

    wire [3:0] bits = bits_m;
    wire [1:0] est = (st == 2'd0) ? bits[1:0] : st;

    always @(posedge clk) begin
        done <= 1'b0;
        op_valid <= 1'b0;
        case (tstate)
            T_IDLE: begin
                if ((tb_prod[rb] != tb_cons[rb]) && !hold) begin
                    a_w <= tba[rb];
                    ti <= {{(13-KW){1'b0}}, tbk[rb]} + 13'd1;
                    krow <= tbk[rb];
                    sbase <= {AW{1'b0}};
                    tn_l <= tn[rb];
                    score_r <= tscore[rb];
                    st <= 2'd0;
                    if (tbh[rb] == {HW{1'b0}}) begin
                        end_i <= 9'd0;
                        end_j <= 9'd0;
                        tstate <= T_FIN;
                    end else tstate <= T_PREP;
                end
            end
            T_PREP: begin
                if ({{(13-AW){1'b0}}, a_w} >= tn_l) begin
                    a_w <= a_w - tn_l[AW-1:0];
                    ti <= ti + P;
                    sbase <= sbase + tn_l[AW-1:0];
                end else begin
                    tj <= {{(13-AW){1'b0}}, a_w} + 13'd1;
                    end_i <= ti[8:0];
                    end_j <= a_w[8:0] + 9'd1;
                    tstate <= T_ISSUE;
                end
            end
            T_ISSUE: begin
                if (ti == 13'd0 || tj == 13'd0) begin
                    tstate <= T_FIN;
                end else begin
                    raddr <= {rb, sbase + tj[AW-1:0] - 1'b1};
                    rsel <= krow;
                    tstate <= T_WAIT;
                end
            end
            T_WAIT: begin
                tstate <= T_WAIT2;
            end
            T_WAIT2: begin
                tstate <= T_USE;
            end
            T_USE: begin
                if (est == 2'd3) begin
                    tstate <= T_FIN;
                end else begin
                    op_valid <= 1'b1;
                    if (est == 2'd0) begin
                        op_data <= 2'd0;
                        ti <= ti - 13'd1;
                        tj <= tj - 13'd1;
                        if (krow == 0) begin
                            krow <= P - 1;
                            sbase <= sbase - tn_l[AW-1:0];
                        end else krow <= krow - 1'b1;
                        st <= 2'd0;
                    end else if (est == 2'd1) begin
                        op_data <= 2'd1;
                        tj <= tj - 13'd1;
                        st <= bits[2] ? 2'd1 : 2'd0;
                    end else begin
                        op_data <= 2'd2;
                        ti <= ti - 13'd1;
                        if (krow == 0) begin
                            krow <= P - 1;
                            sbase <= sbase - tn_l[AW-1:0];
                        end else krow <= krow - 1'b1;
                        st <= bits[3] ? 2'd2 : 2'd0;
                    end
                    tstate <= T_ISSUE;
                end
            end
            T_FIN: begin
                done <= 1'b1;
                score <= score_r;
                tb_cons[rb] <= ~tb_cons[rb];
                rb <= ~rb;
                tstate <= T_IDLE;
            end
            default: tstate <= T_IDLE;
        endcase
    end


`ifdef SW_PROF
    // simulation-only cycle accounting (rtl_prof): every cycle from the first start to tb_sw_top.prof_stop
    integer p_run = 0, p_drain = 0, p_start = 0, p_noin = 0, p_tbbusy = 0;
    integer p_tail = 0, p_tact = 0, p_thold = 0, p_tidle = 0, p_pairs = 0, p_ops = 0, p_issue = 0, p_prep = 0;
    reg p_on = 1'b0, p_pr = 1'b0;
    wire p_tpend = (tb_prod[rb] != tb_cons[rb]);
    always @(posedge clk) begin
        if (do_start) p_on <= 1'b1;
        if ((p_on || do_start) && !tb_sw_top.prof_stop) begin
            if (cstate == C_RUN) p_run = p_run + 1;
            else if (cstate == C_DRAIN) p_drain = p_drain + 1;
            else if (do_start) begin p_start = p_start + 1; p_pairs = p_pairs + 1; end
            else if (in_sent[cb] == in_taken[cb]) begin if (tb_sw_top.all_sent) p_tail = p_tail + 1; else p_noin = p_noin + 1; end
            else p_tbbusy = p_tbbusy + 1;
            if (tstate == T_IDLE) begin
                if (p_tpend && hold) p_thold = p_thold + 1;
                else if (!p_tpend) p_tidle = p_tidle + 1;
                else p_tact = p_tact + 1;
            end else p_tact = p_tact + 1;
            if (tstate == T_PREP) p_prep = p_prep + 1;
            if (op_valid) p_ops = p_ops + 1;
        end
        if (tb_sw_top.prof_dump && !p_pr) begin
            p_pr <= 1'b1;
            $display("PROF arr run %0d drain %0d start %0d noin %0d tail %0d tbbusy %0d | tb active %0d hold %0d idle %0d prep %0d | pairs %0d ops %0d",
                     p_run, p_drain, p_start, p_noin, p_tail, p_tbbusy, p_tact, p_thold, p_tidle, p_prep, p_pairs, p_ops);
        end
    end
`endif

endmodule

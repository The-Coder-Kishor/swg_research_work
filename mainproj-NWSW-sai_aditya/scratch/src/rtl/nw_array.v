`timescale 1ns/1ps

module nw_array #(
    parameter P = 25,
    parameter MAXN = 64,
    parameter MAXS = 4,
    parameter FD = 2
) (
    input clk,
    input ld_ref_we,
    input [$clog2(MAXN)-1:0] ld_ref_addr,
    input [1:0] ld_ref_data,
    input ld_q_we,
    input [((MAXS > 1) ? $clog2(MAXS) : 1)-1:0] ld_q_s,
    input [((P > 1) ? $clog2(P) : 1)-1:0] ld_q_k,
    input [1:0] ld_q_data,
    input start,
    input [12:0] m,
    input [12:0] n,
    output reg busy = 1'b0,
    output reg done = 1'b0,
    output reg op_valid = 1'b0,
    output reg [1:0] op_data = 2'd0,
    output reg signed [15:0] score = 16'sd0
);

    localparam KW = (P > 1) ? $clog2(P) : 1;
    localparam NW = $clog2(MAXN);
    localparam AW = $clog2(MAXS * MAXN);

    localparam IDLE = 3'd0, RUN = 3'd1, DRAIN = 3'd2, T_ISSUE = 3'd3, T_WAIT = 3'd4, T_USE = 3'd5, FIN = 3'd6;

    reg [2:0] state = IDLE;

    reg [1:0] refmem [0:MAXN-1];
    reg [2*P-1:0] qrow [0:MAXS-1];
    reg [5:0] fifo [0:MAXN-1];

    reg [2*P-1:0] qry = {2*P{1'b0}};
    reg [P-1:0] en = {P{1'b0}};
    reg [3:0] u00 = 4'b1111;
    reg [AW-1:0] tbase = {AW{1'b0}};
    reg in_valid = 1'b0;
    reg in_first = 1'b0;
    reg fs_d = 1'b0;
    reg [1:0] ref_q = 2'd0;
    reg [5:0] fifo_q = 6'd0;

    reg [12:0] m_r = 13'd0, n_r = 13'd0, S = 13'd0, rows_last = 13'd0, G = 13'd0;
    reg [12:0] cnt = 13'd0, sidx = 13'd0, dcnt = 13'd0;
    reg [AW:0] tb_acc = {(AW+1){1'b0}};
    reg [12:0] oc = 13'd0, stripe_out_idx = 13'd0, wptr = 13'd0;
    reg signed [15:0] acc = 16'sd0;

    reg [12:0] ti = 13'd0, tj = 13'd0;
    reg [KW-1:0] krow = {KW{1'b0}}, rsel = {KW{1'b0}};
    reg [AW-1:0] sbase = {AW{1'b0}}, raddr = {AW{1'b0}};
    reg [1:0] st = 2'd0;

    wire do_start = (state == IDLE) && start;
    wire out_valid;
    wire [3:0] out_v;
    wire [1:0] out_p;
    wire [P-1:0] tb_we;
    wire [AW*P-1:0] tb_addr;
    wire [4*P-1:0] tb_data;
    wire [4*P-1:0] rd_flat;

    wire [3:0] bv_sel = fs_d ? (in_first ? 4'b1101 : 4'b1111) : fifo_q[3:0];
    wire [1:0] bp_sel = fs_d ? 2'd0 : fifo_q[5:4];

    nw_chain #(.P(P), .AW(AW)) chain (
        .clk(clk), .qry(qry), .en(en), .u00(u00), .tbase(tbase),
        .in_valid(in_valid), .in_first(in_first), .in_ref(ref_q), .in_bv(bv_sel), .in_bp(bp_sel),
        .out_valid(out_valid), .out_v(out_v), .out_p(out_p),
        .tb_we(tb_we), .tb_addr(tb_addr), .tb_data(tb_data)
    );

    genvar k;
    generate
        for (k = 0; k < P; k = k + 1) begin : mem
            (* ram_style = "block" *) reg [3:0] ram [0:(1 << AW) - 1];
            reg [3:0] rd = 4'd0;
            always @(posedge clk) begin
                if (tb_we[k]) ram[tb_addr[AW*k +: AW]] <= tb_data[4*k +: 4];
                rd <= ram[raddr];
            end
            assign rd_flat[4*k +: 4] = rd;
        end
    endgenerate

    reg [2*P-1:0] qtmp;
    always @(posedge clk) begin
        if (ld_ref_we) refmem[ld_ref_addr] <= ld_ref_data;
        if (ld_q_we) begin
            qtmp = qrow[ld_q_s];
            qtmp[2*ld_q_k +: 2] = ld_q_data;
            qrow[ld_q_s] <= qtmp;
        end
    end

    always @(posedge clk) begin
        ref_q <= refmem[cnt[NW-1:0]];
        fifo_q <= fifo[cnt[NW-1:0]];
        if (do_start) begin
            acc <= 16'sd0;
            stripe_out_idx <= 13'd0;
            oc <= 13'd0;
            wptr <= 13'd0;
        end else if (out_valid) begin
            fifo[wptr[NW-1:0]] <= {out_p, out_v};
            if (wptr == n_r - 13'd1) wptr <= 13'd0; else wptr <= wptr + 13'd1;
            if (stripe_out_idx == S - 13'd1) acc <= acc + {{12{out_v[3]}}, out_v};
            if (oc == n_r - 13'd1) begin
                oc <= 13'd0;
                stripe_out_idx <= stripe_out_idx + 13'd1;
            end else oc <= oc + 13'd1;
        end
    end

    wire [3:0] bits = rd_flat[4*rsel +: 4];
    wire [1:0] est = (st == 2'd0) ? bits[1:0] : st;

    integer kk;
    reg [P-1:0] en_tmp;

    always @(posedge clk) begin
        done <= 1'b0;
        op_valid <= 1'b0;
        case (state)
            IDLE: begin
                in_valid <= 1'b0;
                in_first <= 1'b0;
                if (start) begin
                    m_r <= m;
                    n_r <= n;
                    S <= (m + P - 1) / P;
                    rows_last <= m - (((m + P - 1) / P) - 1) * P;
                    G <= (n > P + FD) ? n : P + FD;
                    cnt <= 13'd0;
                    sidx <= 13'd0;
                    tb_acc <= {(AW+1){1'b0}};
                    busy <= 1'b1;
                    state <= RUN;
                end
            end
            RUN: begin
                in_valid <= (cnt < n_r);
                in_first <= (cnt == 13'd0);
                fs_d <= (sidx == 13'd0);
                if (cnt == 13'd0) begin
                    tbase <= tb_acc[AW-1:0];
                    tb_acc <= tb_acc + n_r;
                    qry <= qrow[sidx];
                    for (kk = 0; kk < P; kk = kk + 1)
                        en_tmp[kk] = (sidx != S - 13'd1) ? 1'b1 : (kk < rows_last);
                    en <= en_tmp;
                    u00 <= (sidx == 13'd0) ? 4'b1101 : 4'b1111;
                end
                if (cnt == G - 13'd1) begin
                    cnt <= 13'd0;
                    if (sidx == S - 13'd1) begin
                        state <= DRAIN;
                        dcnt <= 13'd0;
                    end else sidx <= sidx + 13'd1;
                end else cnt <= cnt + 13'd1;
            end
            DRAIN: begin
                in_valid <= 1'b0;
                in_first <= 1'b0;
                dcnt <= dcnt + 13'd1;
                if (dcnt == P + 6) begin
                    score <= acc - (m_r + 13'd2);
                    ti <= m_r;
                    tj <= n_r;
                    krow <= rows_last - 13'd1;
                    sbase <= tb_acc[AW-1:0] - n_r[AW-1:0];
                    st <= 2'd0;
                    state <= T_ISSUE;
                end
            end
            T_ISSUE: begin
                if (ti == 13'd0 && tj == 13'd0) begin
                    state <= FIN;
                end else if (ti == 13'd0) begin
                    op_valid <= 1'b1;
                    op_data <= 2'd1;
                    tj <= tj - 13'd1;
                end else if (tj == 13'd0) begin
                    op_valid <= 1'b1;
                    op_data <= 2'd2;
                    ti <= ti - 13'd1;
                    if (krow == 0) begin
                        krow <= P - 1;
                        sbase <= sbase - n_r[AW-1:0];
                    end else krow <= krow - 1'b1;
                end else begin
                    raddr <= sbase + tj[AW-1:0] - 1'b1;
                    rsel <= krow;
                    state <= T_WAIT;
                end
            end
            T_WAIT: begin
                state <= T_USE;
            end
            T_USE: begin
                op_valid <= 1'b1;
                if (est == 2'd0) begin
                    op_data <= 2'd0;
                    ti <= ti - 13'd1;
                    tj <= tj - 13'd1;
                    if (krow == 0) begin
                        krow <= P - 1;
                        sbase <= sbase - n_r[AW-1:0];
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
                        sbase <= sbase - n_r[AW-1:0];
                    end else krow <= krow - 1'b1;
                    st <= bits[3] ? 2'd2 : 2'd0;
                end
                state <= T_ISSUE;
            end
            FIN: begin
                done <= 1'b1;
                busy <= 1'b0;
                state <= IDLE;
            end
            default: state <= IDLE;
        endcase
    end

endmodule

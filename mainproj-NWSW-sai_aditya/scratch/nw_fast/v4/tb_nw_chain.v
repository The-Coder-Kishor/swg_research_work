`timescale 1ns/1ps

module tb_nw_chain;
    parameter P = 25;
    parameter AW = 9;
    parameter MAXN = 512;
    parameter NMAX = 64;

    reg clk = 1'b0;
    always #5 clk = ~clk;

    reg [2*P-1:0] qry;
    reg [4:0] tap_k;
    wire tap_valid;
    wire [3:0] tap_v;
    reg [3:0] u00;
    reg [AW-1:0] tbase;
    reg in_valid;
    reg in_ls;
    reg in_first;
    reg [1:0] in_ref;
    reg [3:0] in_bv;
    reg [1:0] in_bp;
    wire out_valid;
    wire [3:0] out_v;
    wire [1:0] out_p;
    wire [P-1:0] tb_we;
    wire [AW*P-1:0] tb_addr;
    wire [4*P-1:0] tb_data;

    nw_chain #(.P(P), .AW(AW)) dut (
        .clk(clk), .qry(qry), .tap_k(tap_k), .u00(u00), .tbase(tbase),
        .in_valid(in_valid), .in_ls(in_ls), .in_first(in_first), .in_ref(in_ref), .in_bv(in_bv), .in_bp(in_bp),
        .tap_valid(tap_valid), .tap_v(tap_v), .out_valid(out_valid), .out_v(out_v), .out_p(out_p),
        .tb_we(tb_we), .tb_addr(tb_addr), .tb_data(tb_data)
    );

    reg [3:0] mem [0:P*MAXN-1];
    integer kk;
    always @(posedge clk) begin
        for (kk = 0; kk < P; kk = kk + 1)
            if (tb_we[kk]) mem[kk*MAXN + tb_addr[kk*AW +: AW]] <= tb_data[kk*4 +: 4];
    end

    integer q [0:127];
    integer r [0:255];
    integer expb [0:100*NMAX];
    integer prevV [0:NMAX-1];
    integer prevP [0:NMAX-1];
    integer newV [0:NMAX-1];
    integer newP [0:NMAX-1];

    integer tmp, fd, npairs, pi, m, n, want, i, j, s, k, t, rows, S, outcnt, rc;
    integer score_bad, bit_bad, cases, skipped, got, sum, row, sk, kr;
    integer vsig;
    reg [3:0] ev;

    initial begin
        score_bad = 0; bit_bad = 0; cases = 0; skipped = 0;
        qry = 0; tap_k = 0; u00 = 4'b1111; tbase = 0;
        in_valid = 0; in_ls = 0; in_first = 0; in_ref = 0; in_bv = 0; in_bp = 0;
        fd = $fopen("vectors.txt", "r");
        if (fd == 0) begin
            $display("FAIL cannot open vectors.txt");
            $finish;
        end
        rc = $fscanf(fd, "%d", npairs);
        for (pi = 0; pi < npairs; pi = pi + 1) begin
            rc = $fscanf(fd, "%d %d", m, n);
            for (i = 0; i < m; i = i + 1) begin rc = $fscanf(fd, "%d", tmp); q[i] = tmp; end
            for (j = 0; j < n; j = j + 1) begin rc = $fscanf(fd, "%d", tmp); r[j] = tmp; end
            rc = $fscanf(fd, "%d", want);
            for (i = 1; i <= m; i = i + 1)
                for (j = 1; j <= n; j = j + 1)
                    begin rc = $fscanf(fd, "%d", tmp); expb[i*NMAX + j] = tmp; end
            S = (m + P - 1) / P;
            if (S * n > MAXN) begin
                skipped = skipped + 1;
            end else begin
                for (s = 0; s < S; s = s + 1) begin
                    rows = m - s * P;
                    if (rows > P) rows = P;
                    qry = 0;
                    tap_k = rows - 1;
                    for (k = 0; k < P; k = k + 1) begin
                        if (k < rows) begin
                            qry[2*k +: 2] = q[s*P + k];
                        end
                    end
                    u00 = (s == 0) ? 4'b1101 : 4'b1111;
                    tbase = s * n;
                    outcnt = 0;
                    for (t = 0; t < n + P + 4; t = t + 1) begin
                        in_valid = (t < n);
                        in_ls = (t < n) && (s == S - 1);
                        in_first = (t == 0);
                        in_ref = (t < n) ? r[t] : 0;
                        if (t < n) begin
                            if (s == 0) begin
                                in_bv = (t == 0) ? 4'b1101 : 4'b1111;
                                in_bp = 2'd0;
                            end else begin
                                in_bv = prevV[t];
                                in_bp = prevP[t];
                            end
                        end else begin
                            in_bv = 0;
                            in_bp = 0;
                        end
                        @(posedge clk);
                        #1;
                        if (s == S - 1) begin
                            if (tap_valid) begin
                                newV[outcnt] = tap_v;
                                newP[outcnt] = 0;
                                outcnt = outcnt + 1;
                            end
                        end else if (out_valid) begin
                            newV[outcnt] = out_v;
                            newP[outcnt] = out_p;
                            outcnt = outcnt + 1;
                        end
                    end
                    if (outcnt != n) begin
                        $display("pair %0d stripe %0d: expected %0d outputs, got %0d", pi, s, n, outcnt);
                        score_bad = score_bad + 1;
                    end
                    for (j = 0; j < n; j = j + 1) begin
                        prevV[j] = newV[j];
                        prevP[j] = newP[j];
                    end
                end
                sum = 0;
                for (j = 0; j < n; j = j + 1) begin
                    vsig = prevV[j];
                    if (vsig > 7) vsig = vsig - 16;
                    sum = sum + vsig;
                end
                got = -(3 + (m - 1)) + sum;
                cases = cases + 1;
                if (got != want) begin
                    if (score_bad < 5) $display("pair %0d (m=%0d n=%0d): score %0d, want %0d", pi, m, n, got, want);
                    score_bad = score_bad + 1;
                end
                for (i = 1; i <= m; i = i + 1) begin
                    sk = (i - 1) / P;
                    kr = (i - 1) % P;
                    for (j = 1; j <= n; j = j + 1) begin
                        ev = expb[i*NMAX + j];
                        if (mem[kr*MAXN + sk*n + (j - 1)] !== ev) begin
                            if (bit_bad < 5)
                                $display("pair %0d cell (%0d,%0d): bits %0d, want %0d", pi, i, j,
                                         mem[kr*MAXN + sk*n + (j - 1)], expb[i*NMAX + j]);
                            bit_bad = bit_bad + 1;
                        end
                    end
                end
            end
        end
        $display("RTL chain P=%0d: %0d pairs (%0d skipped), score mismatches %0d, direction-bit mismatches %0d",
                 P, cases, skipped, score_bad, bit_bad);
        if (score_bad == 0 && bit_bad == 0 && cases > 0) $display("PASS"); else $display("FAIL");
        $finish;
    end
endmodule

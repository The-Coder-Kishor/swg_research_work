`timescale 1ns/1ps

module tb_nw_array;
    parameter P = 25;
    parameter MAXN = 64;
    parameter MAXS = 4;
    parameter FD = 2;

    localparam KW = (P > 1) ? $clog2(P) : 1;
    localparam SW = (MAXS > 1) ? $clog2(MAXS) : 1;

    reg clk = 1'b0;
    always #5 clk = ~clk;

    reg ld_ref_we = 0;
    reg [$clog2(MAXN)-1:0] ld_ref_addr = 0;
    reg [1:0] ld_ref_data = 0;
    reg ld_q_we = 0;
    reg [SW-1:0] ld_q_s = 0;
    reg [KW-1:0] ld_q_k = 0;
    reg [1:0] ld_q_data = 0;
    reg start = 0;
    reg [12:0] m_in = 0, n_in = 0;
    wire busy, done, op_valid;
    wire [1:0] op_data;
    wire signed [15:0] score;

    nw_array #(.P(P), .MAXN(MAXN), .MAXS(MAXS), .FD(FD)) dut (
        .clk(clk),
        .ld_ref_we(ld_ref_we), .ld_ref_addr(ld_ref_addr), .ld_ref_data(ld_ref_data),
        .ld_q_we(ld_q_we), .ld_q_s(ld_q_s), .ld_q_k(ld_q_k), .ld_q_data(ld_q_data),
        .start(start), .m(m_in), .n(n_in),
        .busy(busy), .done(done), .op_valid(op_valid), .op_data(op_data), .score(score)
    );

    integer q [0:127];
    integer r [0:255];
    integer wops [0:511];
    integer gops [0:511];

    integer tmp, rc, fd, npairs, pi, m, n, want, len, i, j, t, opcnt, cyc;
    integer score_bad, path_bad, cases, skipped, cyc_total;

    always @(posedge clk) begin
        if (op_valid) begin
            if (opcnt < 512) gops[opcnt] = op_data;
            opcnt = opcnt + 1;
        end
    end

    initial begin
        score_bad = 0; path_bad = 0; cases = 0; skipped = 0; cyc_total = 0; opcnt = 0;
        fd = $fopen("vectors2.txt", "r");
        if (fd == 0) begin
            $display("FAIL cannot open vectors2.txt");
            $finish;
        end
        rc = $fscanf(fd, "%d", npairs);
        for (pi = 0; pi < npairs; pi = pi + 1) begin
            rc = $fscanf(fd, "%d %d", m, n);
            for (i = 0; i < m; i = i + 1) begin rc = $fscanf(fd, "%d", tmp); q[i] = tmp; end
            for (j = 0; j < n; j = j + 1) begin rc = $fscanf(fd, "%d", tmp); r[j] = tmp; end
            rc = $fscanf(fd, "%d", want);
            rc = $fscanf(fd, "%d", len);
            for (i = 0; i < len; i = i + 1) begin rc = $fscanf(fd, "%d", tmp); wops[i] = tmp; end
            if (((m + P - 1) / P) > MAXS) begin
                skipped = skipped + 1;
            end else begin
                @(posedge clk); #1;
                for (j = 0; j < n; j = j + 1) begin
                    ld_ref_we = 1; ld_ref_addr = j; ld_ref_data = r[j];
                    @(posedge clk); #1;
                end
                ld_ref_we = 0;
                for (i = 0; i < m; i = i + 1) begin
                    ld_q_we = 1; ld_q_s = i / P; ld_q_k = i % P; ld_q_data = q[i];
                    @(posedge clk); #1;
                end
                ld_q_we = 0;
                opcnt = 0;
                m_in = m; n_in = n; start = 1;
                @(posedge clk); #1;
                start = 0;
                cyc = 1;
                while (!done && cyc < 100000) begin
                    @(posedge clk); #1;
                    cyc = cyc + 1;
                end
                @(posedge clk); #1;
                cyc_total = cyc_total + cyc;
                cases = cases + 1;
                if (cyc >= 100000) begin
                    $display("pair %0d: timeout", pi);
                    score_bad = score_bad + 1;
                end
                if (score !== want) begin
                    if (score_bad < 5) $display("pair %0d (m=%0d n=%0d): score %0d, want %0d", pi, m, n, score, want);
                    score_bad = score_bad + 1;
                end
                if (opcnt != len) begin
                    if (path_bad < 5) $display("pair %0d: path length %0d, want %0d", pi, opcnt, len);
                    path_bad = path_bad + 1;
                end else begin
                    for (t = 0; t < len; t = t + 1)
                        if (gops[t] != wops[len - 1 - t]) begin
                            if (path_bad < 5) $display("pair %0d: op %0d differs", pi, t);
                            path_bad = path_bad + 1;
                            t = len;
                        end
                end
                if (pi < 4) $display("pair %0d: m=%0d n=%0d steps=%0d cycles=%0d", pi, m, n, len, cyc);
            end
        end
        $display("RTL array P=%0d MAXS=%0d: %0d pairs (%0d skipped), score mismatches %0d, path mismatches %0d, mean cycles %0d",
                 P, MAXS, cases, skipped, score_bad, path_bad, cases > 0 ? cyc_total / cases : 0);
        if (score_bad == 0 && path_bad == 0 && cases > 0) $display("PASS"); else $display("FAIL");
        $finish;
    end
endmodule

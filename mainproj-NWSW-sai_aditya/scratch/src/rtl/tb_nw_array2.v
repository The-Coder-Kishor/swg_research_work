`timescale 1ns/1ps

module tb_nw_array2;
    parameter P = 25;
    parameter MAXN = 64;
    parameter MAXS = 4;
    parameter FD = 2;
    parameter NPMAX = 256;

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
    reg commit = 0;
    reg [12:0] m_in = 0, n_in = 0;
    wire can_load, done, op_valid;
    wire [1:0] op_data;
    wire signed [15:0] score;

    nw_array2 #(.P(P), .MAXN(MAXN), .MAXS(MAXS), .FD(FD)) dut (
        .clk(clk),
        .ld_ref_we(ld_ref_we), .ld_ref_addr(ld_ref_addr), .ld_ref_data(ld_ref_data),
        .ld_q_we(ld_q_we), .ld_q_s(ld_q_s), .ld_q_k(ld_q_k), .ld_q_data(ld_q_data),
        .commit(commit), .m(m_in), .n(n_in),
        .can_load(can_load), .done(done), .op_valid(op_valid), .op_data(op_data), .score(score)
    );

    integer qa [0:NPMAX*256-1];
    integer ra [0:NPMAX*512-1];
    integer oa [0:NPMAX*1024-1];
    integer ma [0:NPMAX-1];
    integer na [0:NPMAX-1];
    integer wa [0:NPMAX-1];
    integer la [0:NPMAX-1];
    integer vid [0:NPMAX-1];
    integer gops [0:1023];

    reg [1023:0] fname;
    integer tmp, rc, fd, npairs, pi, vi, nv, i, j, t, opcnt, ci, cycles, t_first, t_last;
    integer score_bad, path_bad, skipped;
    integer cells_total, pc;

    always @(posedge clk) cycles = cycles + 1;

    always @(posedge clk) begin
        if (op_valid) begin
            if (opcnt < 1024) gops[opcnt] = op_data;
            opcnt = opcnt + 1;
        end
        if (done) begin
            pc = vid[ci];
            if (score !== wa[pc]) begin
                if (score_bad < 5) $display("pair %0d (m=%0d n=%0d): score %0d, want %0d", pc, ma[pc], na[pc], score, wa[pc]);
                score_bad = score_bad + 1;
            end
            if (opcnt != la[pc]) begin
                if (path_bad < 5) $display("pair %0d: path length %0d, want %0d", pc, opcnt, la[pc]);
                path_bad = path_bad + 1;
            end else begin
                for (t = 0; t < la[pc]; t = t + 1)
                    if (gops[t] != oa[pc*1024 + la[pc] - 1 - t]) begin
                        if (path_bad < 5) $display("pair %0d: op %0d differs", pc, t);
                        path_bad = path_bad + 1;
                        t = la[pc];
                    end
            end
            opcnt = 0;
            ci = ci + 1;
            t_last = cycles;
        end
    end

    initial begin
        score_bad = 0; path_bad = 0; skipped = 0; opcnt = 0; ci = 0; cycles = 0; t_first = -1; t_last = 0;
        cells_total = 0; nv = 0;
        if (!$value$plusargs("vec=%s", fname)) fname = "vectors2.txt";
        fd = $fopen(fname, "r");
        if (fd == 0) begin
            $display("FAIL cannot open vector file");
            $finish;
        end
        rc = $fscanf(fd, "%d", npairs);
        for (pi = 0; pi < npairs; pi = pi + 1) begin
            rc = $fscanf(fd, "%d %d", ma[pi], na[pi]);
            for (i = 0; i < ma[pi]; i = i + 1) begin rc = $fscanf(fd, "%d", tmp); qa[pi*256 + i] = tmp; end
            for (j = 0; j < na[pi]; j = j + 1) begin rc = $fscanf(fd, "%d", tmp); ra[pi*512 + j] = tmp; end
            rc = $fscanf(fd, "%d", wa[pi]);
            rc = $fscanf(fd, "%d", la[pi]);
            for (i = 0; i < la[pi]; i = i + 1) begin rc = $fscanf(fd, "%d", tmp); oa[pi*1024 + i] = tmp; end
            if (((ma[pi] + P - 1) / P) > MAXS || na[pi] > MAXN) skipped = skipped + 1;
            else begin
                vid[nv] = pi;
                nv = nv + 1;
                cells_total = cells_total + ma[pi] * na[pi];
            end
        end
        @(posedge clk); #1;
        for (vi = 0; vi < nv; vi = vi + 1) begin
            pi = vid[vi];
            while (!can_load) begin @(posedge clk); #1; end
            for (j = 0; j < na[pi]; j = j + 1) begin
                ld_ref_we = 1; ld_ref_addr = j; ld_ref_data = ra[pi*512 + j];
                @(posedge clk); #1;
            end
            ld_ref_we = 0;
            for (i = 0; i < ma[pi]; i = i + 1) begin
                ld_q_we = 1; ld_q_s = i / P; ld_q_k = i % P; ld_q_data = qa[pi*256 + i];
                @(posedge clk); #1;
            end
            ld_q_we = 0;
            m_in = ma[pi]; n_in = na[pi]; commit = 1;
            if (t_first < 0) t_first = cycles;
            @(posedge clk); #1;
            commit = 0;
        end
        j = 0;
        while (ci < nv && j < 2000000) begin @(posedge clk); #1; j = j + 1; end
        $display("RTL array2 P=%0d MAXS=%0d: %0d pairs (%0d skipped), score mismatches %0d, path mismatches %0d",
                 P, MAXS, ci, skipped, score_bad, path_bad);
        $display("throughput: %0d cells in %0d cycles = %0d.%02d cells/cycle, %0d%% of P=%0d PEs",
                 cells_total, t_last - t_first, cells_total / (t_last - t_first),
                 (cells_total * 100 / (t_last - t_first)) % 100,
                 cells_total * 100 / ((t_last - t_first) * P), P);
        if (score_bad == 0 && path_bad == 0 && ci == nv && nv > 0) $display("PASS"); else $display("FAIL");
        $finish;
    end
endmodule

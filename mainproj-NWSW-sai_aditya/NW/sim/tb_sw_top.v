`timescale 1ns/1ps

module tb_sw_top;
    parameter P = 25;
    parameter NA = 4;
    parameter MAXN = 256;
    parameter MAXS = 8;
    parameter FD = 3;
    parameter NPMAX = 128;
    parameter NBRAM = 0;
    parameter WB = 128;

    localparam OPSW = (((2 * (MAXS * P + MAXN)) + 63) / 64 * 64);
    localparam RW = OPSW + 63;

    reg clk = 1'b0;
    always #5 clk = ~clk;

    reg s_valid = 1'b0;
    reg [WB-1:0] s_data = {WB{1'b0}};
    wire s_ready;
    wire r_valid;
    reg r_ready_tb = 1'b1;
    integer stallmode, hstallmode, nstall;
    initial begin
        stallmode = $test$plusargs("stall");
        hstallmode = $test$plusargs("hstall");
        nstall = 0;
        $display("TB stallmode=%0d hstallmode=%0d", stallmode, hstallmode);
    end
    // stall: ready 75% of cycles; hstall: ready about 19% of cycles
    always @(posedge clk) begin
        r_ready_tb <= hstallmode ? (($random & 15) < 3) : (stallmode ? (($random & 3) != 0) : 1'b1);
        if (!r_ready_tb) nstall = nstall + 1;
    end
    wire [RW-1:0] r_data;

    sw_top #(.P(P), .NA(NA), .MAXN(MAXN), .MAXS(MAXS), .FD(FD), .NBRAM(NBRAM), .WB(WB)) dut (
        .clk(clk), .s_valid(s_valid), .s_ready(s_ready), .s_data(s_data), .r_ready(r_ready_tb),
        .r_valid(r_valid), .r_data(r_data)
    );

    integer qa [0:NPMAX*256-1];
    integer ra [0:NPMAX*512-1];
    integer oa [0:NPMAX*1024-1];
    integer ma [0:NPMAX-1];
    integer na [0:NPMAX-1];
    integer wa [0:NPMAX-1];
    integer la [0:NPMAX-1];
    integer ea [0:NPMAX-1];
    integer eb [0:NPMAX-1];
    integer vid [0:NPMAX-1];
    reg seen [0:NPMAX-1];

    reg [1023:0] fname;
    integer t_in_last = 0;
    integer tmp, rc, fd, npairs, pi, vi, nv, i, j, w, s, c, f, cycles, t_first, t_last, cells_total;
    integer got, score_bad, path_bad, tag_bad, skipped, rtag, rsc, rn, rei, rej;

    // per-array occupancy monitor on unit 0 (counts from the first input beat to the end of the run)
    integer n_run = 0, n_drain = 0, n_idle_pend = 0, n_idle_none = 0, n_walk = 0, n_walk_hold = 0, n_mon = 0;
    wire [1:0] mon_cs = dut.units[0].u.arr.cstate;
    wire [2:0] mon_ts = dut.units[0].u.arr.tstate;
    wire mon_pend = (dut.units[0].u.arr.in_sent[dut.units[0].u.arr.cb] != dut.units[0].u.arr.in_taken[dut.units[0].u.arr.cb]);
    wire mon_tbfull = (dut.units[0].u.arr.tb_prod[dut.units[0].u.arr.wb] != dut.units[0].u.arr.tb_cons[dut.units[0].u.arr.wb]);
    integer n_idle_tbfull = 0;
    always @(posedge clk) if (t_first >= 0 && got < nv) begin
        n_mon = n_mon + 1;
        case (mon_cs)
            2'd1: n_run = n_run + 1;
            2'd2: n_drain = n_drain + 1;
            default: if (mon_pend && mon_tbfull) n_idle_tbfull = n_idle_tbfull + 1;
                     else if (mon_pend) n_idle_pend = n_idle_pend + 1;
                     else n_idle_none = n_idle_none + 1;
        endcase
        if (mon_ts != 3'd0) n_walk = n_walk + 1;
    end
    reg [WB-1:0] beat;
    reg acc;
    reg [1:0] opv;

    always @(posedge clk) cycles = cycles + 1;

    always @(posedge clk) begin
        if (r_valid) begin
            rtag = r_data[15:0];
            rsc = $signed(r_data[31:16]);
            rn = r_data[44:32];
            rei = r_data[45 + OPSW +: 9];
            rej = r_data[45 + OPSW + 9 +: 9];
            got = got + 1;
            t_last = cycles;
            if (got==1 || got==100 || got==250 || got==500 || got==750 || got==1000) $display("DBG result %0d at cycle %0d (last input beat at %0d)", got, cycles - t_first, t_in_last - t_first);
            if (rtag >= NPMAX || seen[rtag]) begin
                tag_bad = tag_bad + 1;
                if (tag_bad < 5) $display("bad or repeated tag %0d", rtag);
            end else begin
                seen[rtag] = 1'b1;
                if (rsc != wa[rtag]) begin
                    if (score_bad < 5) $display("pair %0d: score %0d, want %0d", rtag, rsc, wa[rtag]);
                    score_bad = score_bad + 1;
                end
                if (rei != ea[rtag] || rej != eb[rtag]) begin
                    if (path_bad < 5) $display("pair %0d: end (%0d,%0d), want (%0d,%0d)", rtag, rei, rej, ea[rtag], eb[rtag]);
                    path_bad = path_bad + 1;
                end
                if (rn != la[rtag]) begin
                    if (path_bad < 5) $display("pair %0d: nops %0d, want %0d", rtag, rn, la[rtag]);
                    path_bad = path_bad + 1;
                end else begin
                    for (f = 0; f < la[rtag]; f = f + 1) begin
                        opv = r_data[45 + OPSW - 2*f - 2 +: 2];
                        if (opv != oa[rtag*1024 + f]) begin
                            if (path_bad < 5) $display("pair %0d: op %0d differs", rtag, f);
                            path_bad = path_bad + 1;
                            f = la[rtag];
                        end
                    end
                end
            end
        end
    end

    task send_beat;
        input [WB-1:0] d;
        begin
            s_valid = 1'b1;
            s_data = d;
            acc = 1'b0;
            while (!acc) begin
                @(negedge clk);
                acc = s_ready;
                @(posedge clk);
                #1;
            end
            if (t_first < 0) t_first = cycles;
            t_in_last = cycles;
            s_valid = 1'b0;
        end
    endtask

    initial begin
        score_bad = 0; path_bad = 0; tag_bad = 0; skipped = 0; got = 0; cycles = 0; t_first = -1; t_last = 0;
        cells_total = 0; nv = 0;
        for (i = 0; i < NPMAX; i = i + 1) seen[i] = 1'b0;
        if (!$value$plusargs("vec=%s", fname)) fname = "sw_vec1.txt";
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
            rc = $fscanf(fd, "%d %d", ea[pi], eb[pi]);
            if (((ma[pi] + P - 1) / P) > MAXS || na[pi] > MAXN || pi >= NPMAX) skipped = skipped + 1;
            else begin
                vid[nv] = pi;
                nv = nv + 1;
                cells_total = cells_total + ma[pi] * na[pi];
            end
        end
        @(posedge clk); #1;
        for (vi = 0; vi < nv; vi = vi + 1) begin
            pi = vid[vi];
            beat = {WB{1'b0}};
            beat[12:0] = ma[pi];
            beat[25:13] = na[pi];
            beat[41:26] = pi;
            beat[54:42] = (ma[pi] + P - 1) / P;
            beat[67:55] = ma[pi] - (((ma[pi] + P - 1) / P) - 1) * P;
            // packed input (rtl_v12): stripe 0 in the header beat at bit 68, then stripes s, s+1 per beat
            for (c = 0; c < P; c = c + 1)
                if (c < ma[pi]) beat[68 + 2*c +: 2] = qa[pi*256 + c];
            send_beat(beat);
            for (s = 1; s < (ma[pi] + P - 1) / P; s = s + 2) begin
                beat = {WB{1'b0}};
                for (c = 0; c < 2*P; c = c + 1)
                    if (s*P + c < ma[pi]) beat[2*c +: 2] = qa[pi*256 + s*P + c];
                send_beat(beat);
            end
            for (w = 0; w < (na[pi] + WB/2 - 1) / (WB/2); w = w + 1) begin
                beat = {WB{1'b0}};
                for (c = 0; c < WB/2; c = c + 1)
                    if (w*(WB/2) + c < na[pi]) beat[2*c +: 2] = ra[pi*512 + w*(WB/2) + c];
                send_beat(beat);
            end
        end
        i = 0;
        while (got < nv && i < 3000000) begin @(posedge clk); #1; i = i + 1; end
        $display("SW RTL top P=%0d NA=%0d: %0d of %0d pairs returned (%0d skipped), score mismatches %0d, path mismatches %0d, tag errors %0d",
                 P, NA, got, nv, skipped, score_bad, path_bad, tag_bad);
        $display("throughput: %0d cells in %0d cycles = %0d cells/cycle, %0d%% of %0d PEs",
                 cells_total, t_last - t_first, cells_total / (t_last - t_first),
                 cells_total * 100 / ((t_last - t_first) * P * NA), P * NA);
        $display("TB cycles with r_ready low: %0d", nstall);
        $display("unit0 cycles %0d: run %0d, drain %0d, idle with pair waiting for tb bank %0d, idle with pair waiting %0d, idle no pair %0d, walker busy %0d", n_mon, n_run, n_drain, n_idle_tbfull, n_idle_pend, n_idle_none, n_walk);
        if (score_bad == 0 && path_bad == 0 && tag_bad == 0 && got == nv && nv > 0) $display("PASS"); else $display("FAIL");
        $finish;
    end
endmodule

`timescale 1ns/1ps

module tb_nw_axis;
    parameter P = 25;
    parameter NA = 4;
    parameter MAXN = 256;
    parameter MAXS = 8;
    parameter FD = 2;
    parameter OB = 512;
    parameter NPMAX = 256;

    localparam OPSW = (((2 * (MAXS * P + MAXN)) + 63) / 64 * 64);
    localparam RW = OPSW + 45;
    localparam NB = (RW + OB - 1) / OB;

    reg clk = 1'b0;
    always #5 clk = ~clk;

    reg [127:0] s_tdata = 128'd0;
    reg s_tvalid = 1'b0;
    wire s_tready;
    wire [OB-1:0] m_tdata;
    wire m_tvalid;
    reg m_tready = 1'b1;
    wire m_tlast;

    integer stallmode;
    initial stallmode = $test$plusargs("stall");
    integer lfsr;
    initial lfsr = 32'h1234abcd;
    always @(posedge clk) begin
        lfsr = lfsr * 1103515245 + 12345;
        m_tready <= stallmode ? (lfsr[18:16] > 2) : 1'b1;
    end

    nw_axis #(.P(P), .NA(NA), .MAXN(MAXN), .MAXS(MAXS), .FD(FD), .OB(OB)) dut (
        .ap_clk(clk),
        .s_axis_tdata(s_tdata), .s_axis_tvalid(s_tvalid), .s_axis_tready(s_tready),
        .m_axis_tdata(m_tdata), .m_axis_tvalid(m_tvalid), .m_axis_tready(m_tready), .m_axis_tlast(m_tlast)
    );

    integer qa [0:NPMAX*256-1];
    integer ra [0:NPMAX*512-1];
    integer oa [0:NPMAX*1024-1];
    integer ma [0:NPMAX-1];
    integer na [0:NPMAX-1];
    integer wa [0:NPMAX-1];
    integer la [0:NPMAX-1];
    integer vid [0:NPMAX-1];
    reg seen [0:NPMAX-1];

    reg [1023:0] fname;
    reg [NB*OB-1:0] rbuf;
    integer bcnt;
    integer tmp, rc, fd, npairs, pi, vi, nv, i, j, w, s, c, f, cycles, t_first, t_last, cells_total;
    integer got, score_bad, path_bad, tag_bad, skipped, rtag, rsc, rn, beats_bad;
    reg [127:0] beat;
    reg acc;
    reg [1:0] opv;
    reg [RW-1:0] rd;

    always @(posedge clk) cycles = cycles + 1;

    always @(posedge clk) begin
        if (m_tvalid && m_tready) begin
            rbuf[bcnt*OB +: OB] = m_tdata;
            if (m_tlast) begin
                if (bcnt != NB - 1) begin
                    beats_bad = beats_bad + 1;
                    if (beats_bad < 5) $display("tlast after %0d beats, expected %0d", bcnt + 1, NB);
                end
                bcnt = 0;
                rd = rbuf[RW-1:0];
                rtag = rd[15:0];
                rsc = $signed(rd[31:16]);
                rn = rd[44:32];
                got = got + 1;
                t_last = cycles;
                if (rtag >= NPMAX || seen[rtag]) begin
                    tag_bad = tag_bad + 1;
                    if (tag_bad < 5) $display("bad or repeated tag %0d", rtag);
                end else begin
                    seen[rtag] = 1'b1;
                    if (rsc != wa[rtag]) begin
                        if (score_bad < 5) $display("pair %0d: score %0d, want %0d", rtag, rsc, wa[rtag]);
                        score_bad = score_bad + 1;
                    end
                    if (rn != la[rtag]) begin
                        if (path_bad < 5) $display("pair %0d: nops %0d, want %0d", rtag, rn, la[rtag]);
                        path_bad = path_bad + 1;
                    end else begin
                        for (f = 0; f < la[rtag]; f = f + 1) begin
                            opv = rd[45 + OPSW - 2*f - 2 +: 2];
                            if (opv != oa[rtag*1024 + f]) begin
                                if (path_bad < 5) $display("pair %0d: op %0d differs", rtag, f);
                                path_bad = path_bad + 1;
                                f = la[rtag];
                            end
                        end
                    end
                end
            end else bcnt = bcnt + 1;
        end
    end

    task send_beat;
        input [127:0] d;
        begin
            s_tvalid = 1'b1;
            s_tdata = d;
            acc = 1'b0;
            while (!acc) begin
                @(negedge clk);
                acc = s_tready;
                @(posedge clk);
                #1;
            end
            if (t_first < 0) t_first = cycles;
            s_tvalid = 1'b0;
        end
    endtask

    initial begin
        score_bad = 0; path_bad = 0; tag_bad = 0; beats_bad = 0; skipped = 0; got = 0; cycles = 0;
        t_first = -1; t_last = 0; cells_total = 0; nv = 0; bcnt = 0;
        for (i = 0; i < NPMAX; i = i + 1) seen[i] = 1'b0;
        if (!$value$plusargs("vec=%s", fname)) fname = "vectors3.txt";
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
            beat = 128'd0;
            beat[12:0] = ma[pi];
            beat[25:13] = na[pi];
            beat[41:26] = pi;
            beat[54:42] = (ma[pi] + P - 1) / P;
            beat[67:55] = ma[pi] - (((ma[pi] + P - 1) / P) - 1) * P;
            send_beat(beat);
            for (s = 0; s < (ma[pi] + P - 1) / P; s = s + 1) begin
                beat = 128'd0;
                for (c = 0; c < P; c = c + 1)
                    if (s*P + c < ma[pi]) beat[2*c +: 2] = qa[pi*256 + s*P + c];
                send_beat(beat);
            end
            for (w = 0; w < (na[pi] + 63) / 64; w = w + 1) begin
                beat = 128'd0;
                for (c = 0; c < 64; c = c + 1)
                    if (w*64 + c < na[pi]) beat[2*c +: 2] = ra[pi*512 + w*64 + c];
                send_beat(beat);
            end
        end
        i = 0;
        while (got < nv && i < 3000000) begin @(posedge clk); #1; i = i + 1; end
        $display("RTL axis P=%0d NA=%0d OB=%0d beats/result=%0d: %0d of %0d pairs returned (%0d skipped), score mismatches %0d, path mismatches %0d, tag errors %0d, framing errors %0d",
                 P, NA, OB, NB, got, nv, skipped, score_bad, path_bad, tag_bad, beats_bad);
        $display("throughput: %0d cells in %0d cycles = %0d cells/cycle, %0d%% of %0d PEs",
                 cells_total, t_last - t_first, cells_total / (t_last - t_first),
                 cells_total * 100 / ((t_last - t_first) * P * NA), P * NA);
        if (score_bad == 0 && path_bad == 0 && tag_bad == 0 && beats_bad == 0 && got == nv && nv > 0) $display("PASS"); else $display("FAIL");
        $finish;
    end
endmodule

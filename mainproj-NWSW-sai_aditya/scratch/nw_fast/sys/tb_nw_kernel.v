`timescale 1ns/1ps

module tb_nw_kernel;
    parameter P = 25;
    parameter NA = 4;
    parameter MAXN = 256;
    parameter MAXS = 8;
    parameter FD = 2;
    parameter OB = 512;
    parameter MAXBEATS = 262144;

    reg clk = 1'b0;
    always #5 clk = ~clk;

    reg [127:0] s_tdata = 128'd0;
    reg [15:0] s_tkeep = 16'd0;
    reg s_tlast = 1'b0;
    reg s_tvalid = 1'b0;
    wire s_tready;
    wire [OB-1:0] m_tdata;
    wire [63:0] m_tkeep;
    wire [63:0] m_tstrb;
    integer keep_bad = 0;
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

    nw_kernel #(.P(P), .NA(NA), .MAXN(MAXN), .MAXS(MAXS), .FD(FD)) dut (
        .ap_clk(clk), .ap_rst_n(1'b1),
        .s_axis_tdata(s_tdata), .s_axis_tkeep(s_tkeep), .s_axis_tstrb(s_tkeep), .s_axis_tlast(s_tlast),
        .s_axis_tvalid(s_tvalid), .s_axis_tready(s_tready),
        .m_axis_tdata(m_tdata), .m_axis_tkeep(m_tkeep), .m_axis_tstrb(m_tstrb),
        .m_axis_tvalid(m_tvalid), .m_axis_tready(m_tready), .m_axis_tlast(m_tlast)
    );

    reg [127:0] mem [0:MAXBEATS+1];
    reg [1023:0] fin;
    reg [1023:0] fout;
    integer fo, i, nbeats, npairs, got, cycles, t_first, t_last;
    reg acc;

    always @(posedge clk) cycles = cycles + 1;

    always @(posedge clk) begin
        if (m_tvalid && m_tready) begin
            if (m_tkeep !== {64{1'b1}} || m_tstrb !== {64{1'b1}}) keep_bad = keep_bad + 1;
            $fdisplay(fo, "%0d %h", m_tlast, m_tdata);
            if (m_tlast) begin
                got = got + 1;
                t_last = cycles;
            end
        end
    end

    task send_beat;
        input [127:0] d;
        input integer idx;
        begin
            s_tvalid = 1'b1;
            s_tdata = d;
            s_tkeep = 16'hFFFF;
            s_tlast = (idx == nbeats - 1);
            acc = 1'b0;
            while (!acc) begin
                @(negedge clk);
                acc = s_tready;
                @(posedge clk);
                #1;
            end
            if (t_first < 0) t_first = cycles;
            s_tvalid = 1'b0;
            s_tkeep = 16'd0;
            s_tlast = 1'b0;
        end
    endtask

    initial begin
        got = 0; cycles = 0; t_first = -1; t_last = 0;
        if (!$value$plusargs("in=%s", fin)) fin = "stream.hex";
        if (!$value$plusargs("out=%s", fout)) fout = "result.hex";
        $readmemh(fin, mem);
        nbeats = mem[0];
        npairs = mem[1];
        fo = $fopen(fout, "w");
        @(posedge clk); #1;
        for (i = 0; i < nbeats; i = i + 1) send_beat(mem[2 + i], i);
        i = 0;
        while (got < npairs && i < 5000000) begin @(posedge clk); #1; i = i + 1; end
        $fclose(fo);
        $display("kernel wrapper: %0d beats with keep or strb not all ones", keep_bad);
        $display("stream done: %0d beats in, %0d of %0d results out, %0d cycles from first input beat to last result", nbeats, got, npairs, t_last - t_first);
        $finish;
    end
endmodule

`timescale 1ns/1ps

// v7: every arithmetic step of the loop is a constant lookup table, so no
// adder carry chain is inferred. t1, t2 are 6-input functions, dq0 / dir / dz
// are 9-input functions, dsub / gcode are 7-input functions.
// SW extras (see v5): zero-diagonal clamp via a flag z carried down the
// chain, absolute score tracked one stage behind the loop.
module sw_pe #(parameter AW = 9, parameter HW = 9) (
    input clk,
    input mclr,
    input [1:0] qnext,
    input en_next,
    input [AW-1:0] tbase,
    input [3:0] vU_in,
    input [1:0] pU_in,
    input zU_in,
    input [1:0] ch_nx,
    input vl_in,
    input fsn,
    output reg [3:0] v_o = 4'd0,
    output reg [1:0] p_o = 2'd0,
    output reg z_o = 1'b0,
    output reg [1:0] ch_o = 2'd0,
    output reg vl_o = 1'b0,
    output reg fs_o = 1'b0,
    output tb_we,
    output [AW-1:0] tb_addr,
    output [3:0] tb_data,
    output reg [HW-1:0] h_max = {HW{1'b0}},
    output reg [AW-1:0] a_max = {AW{1'b0}}
);

    // ---- reference functions (used only to fill the tables) ----
    function [3:0] f_tsum(input [1:0] c, input [3:0] x);
        integer r;
        begin
            r = c + ($signed({{28{x[3]}}, x})) - 3;
            f_tsum = r[3:0];
        end
    endfunction

    function integer f_s(input sf);
        f_s = sf ? 2 : -1;
    endfunction

    function [2:0] f_dmax(input [3:0] t1, input [3:0] t2, input sf);
        integer a, b, c, m;
        begin
            a = $signed({{28{t1[3]}}, t1});
            b = $signed({{28{t2[3]}}, t2});
            c = f_s(sf);
            m = a;
            if (b > m) m = b;
            if (c > m) m = c;
            f_dmax = m + 1;
        end
    endfunction

    function [1:0] f_dir(input [3:0] t1, input [3:0] t2, input sf);
        integer a, b, c;
        reg ge, fw;
        begin
            a = $signed({{28{t1[3]}}, t1});
            b = $signed({{28{t2[3]}}, t2});
            c = f_s(sf);
            ge = (a > c);
            fw = (b > c) && (b > a);
            f_dir = fw ? 2'd2 : (ge ? 2'd1 : 2'd0);
        end
    endfunction

    function [3:0] f_dsub(input [2:0] dq, input [3:0] x);
        integer r;
        begin
            r = $signed({1'b0, dq}) - 1 - $signed({{28{x[3]}}, x});
            f_dsub = r[3:0];
        end
    endfunction

    function [1:0] f_gcode(input [2:0] dq, input [3:0] t);
        integer r;
        begin
            r = $signed({{28{t[3]}}, t}) - ($signed({1'b0, dq}) - 1) + 2;
            if (r < 0) r = 0;
            f_gcode = r[1:0];
        end
    endfunction

    // ---- table builders ----
    function [255:0] mk_ts(input d);      // index {c[1:0], x[3:0]}
        integer i;
        begin
            mk_ts = 256'd0;
            for (i = 0; i < 64; i = i + 1) mk_ts[i*4 +: 4] = f_tsum(i[5:4], i[3:0]);
        end
    endfunction

    function [1535:0] mk_dq(input d);     // index {sf, t1, t2}
        integer i;
        begin
            mk_dq = 1536'd0;
            for (i = 0; i < 512; i = i + 1) mk_dq[i*3 +: 3] = f_dmax(i[7:4], i[3:0], i[8]);
        end
    endfunction

    function [511:0] mk_dz(input d);      // dq0 == 0
        integer i;
        begin
            mk_dz = 512'd0;
            for (i = 0; i < 512; i = i + 1) mk_dz[i] = (f_dmax(i[7:4], i[3:0], i[8]) == 3'd0);
        end
    endfunction

    function [1023:0] mk_dr(input d);     // index {sf, t1, t2}
        integer i;
        begin
            mk_dr = 1024'd0;
            for (i = 0; i < 512; i = i + 1) mk_dr[i*2 +: 2] = f_dir(i[7:4], i[3:0], i[8]);
        end
    endfunction

    function [511:0] mk_ds(input d);      // index {dq[2:0], x[3:0]}
        integer i;
        begin
            mk_ds = 512'd0;
            for (i = 0; i < 128; i = i + 1) mk_ds[i*4 +: 4] = f_dsub(i[6:4], i[3:0]);
        end
    endfunction

    function [255:0] mk_gc(input d);      // index {dq[2:0], t[3:0]}
        integer i;
        begin
            mk_gc = 256'd0;
            for (i = 0; i < 128; i = i + 1) mk_gc[i*2 +: 2] = f_gcode(i[6:4], i[3:0]);
        end
    endfunction

    localparam [255:0]  TS = mk_ts(0);
    localparam [1535:0] DQ = mk_dq(0);
    localparam [511:0]  DZ = mk_dz(0);
    localparam [1023:0] DR = mk_dr(0);
    localparam [511:0]  DS = mk_ds(0);
    localparam [255:0]  GC = mk_gc(0);

    reg [1:0] qact = 2'd0;
    reg s_r = 1'b0;
    reg fs_r = 1'b0;
    reg enc = 1'b0;
    reg [3:0] ureg = 4'd0;
    reg [1:0] xreg = 2'd0;
    reg [AW-1:0] areg = {AW{1'b0}};

    wire [3:0] t1 = TS[{xreg, ureg} * 4 +: 4];
    wire [3:0] t2 = TS[{pU_in, vU_in} * 4 +: 4];
    wire [8:0] ix = {s_r, t1, t2};
    wire [2:0] dq0 = DQ[ix * 3 +: 3];
    wire dz0 = DZ[ix];
    wire [1:0] dir0 = DR[ix * 2 +: 2];

    wire zd = fs_r | zU_in;
    wire clamp = zd & dz0;

    // both outcomes are formed in parallel; the clamp only selects at the end
    wire [3:0] vA = DS[{dq0, ureg} * 4 +: 4],   vB = DS[{3'd1, ureg} * 4 +: 4];
    wire [1:0] pA = GC[{dq0, t2} * 2 +: 2],     pB = GC[{3'd1, t2} * 2 +: 2];
    wire [3:0] uA = DS[{dq0, vU_in} * 4 +: 4],  uB = DS[{3'd1, vU_in} * 4 +: 4];
    wire [1:0] xA = GC[{dq0, t1} * 2 +: 2],     xB = GC[{3'd1, t1} * 2 +: 2];

    wire [1:0] dir = clamp ? 2'd3 : dir0;

    wire eb = |xreg;
    wire fb = |pU_in;

    assign tb_we = vl_in;
    assign tb_addr = areg;
    assign tb_data = {fb, eb, dir};

    wire [1:0] qn = fsn ? qnext : qact;

    // score tracking, one stage behind the loop
    reg fs_q = 1'b0;
    reg [HW-1:0] hacc = {HW{1'b0}};
    reg vl2 = 1'b0, en1 = 1'b0, en2 = 1'b0;
    reg [AW-1:0] a1 = {AW{1'b0}}, a2 = {AW{1'b0}};
    wire [HW-1:0] base = fs_q ? {HW{1'b0}} : hacc;
    wire [HW-1:0] hsum = base + {{(HW-4){v_o[3]}}, v_o};
    wire [4:0] nv = 5'd0 - {v_o[3], v_o};
    wire zeq = (base == {{(HW-5){nv[4]}}, nv});

    always @(posedge clk) begin
        qact <= qn;
        s_r <= (ch_nx == qn);
        fs_r <= fsn;
        if (fsn) enc <= en_next;
        ureg <= fsn ? 4'd0 : (clamp ? uB : uA);
        xreg <= fsn ? 2'd0 : (clamp ? xB : xA);
        areg <= fsn ? tbase : areg + 1'b1;
        v_o <= clamp ? vB : vA;
        p_o <= clamp ? pB : pA;
        ch_o <= ch_nx;
        vl_o <= vl_in;
        fs_o <= fsn;

        fs_q <= fs_o;
        hacc <= hsum;
        z_o <= zeq;
        vl2 <= vl_o;
        en1 <= enc;
        en2 <= en1;
        a1 <= areg;
        a2 <= a1;
        if (mclr) begin
            h_max <= {HW{1'b0}};
            a_max <= {AW{1'b0}};
        end else if (vl2 && en2 && hacc > h_max) begin
            h_max <= hacc;
            a_max <= a2;
        end
    end

endmodule

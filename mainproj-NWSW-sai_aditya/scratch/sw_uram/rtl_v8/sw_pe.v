`timescale 1ns/1ps

// Short-loop SW PE. Same arithmetic as the NW v4 PE (lookahead first-column
// load, registered match flag, table-style functions, no per-PE enable) plus:
//  - zero-diagonal clamp (direction code 3). The old test hL == uL is the
//    same as "the diagonal cell is zero", so a flag z travels down the chain
//    with v and p: z_o of PE k is [H(k, j-1) == 0] next to the column j value.
//  - absolute score is kept off the loop: hacc follows the horizontal
//    differences one cycle late and feeds the per-PE best score / address.
module sw_pe #(parameter AW = 9, parameter HW = 9) (
    input clk,
    input mclr,
    input [1:0] qnext,
    input en_next,
    input [AW-1:0] tbase,
    input [3:0] vU_in,
    input [3:0] vU2_in,   // second copy of vU_in (fanout split)
    input [1:0] pU_in,
    input [1:0] pU2_in,   // second copy of pU_in (fanout split)
    input zU_in,
    input [1:0] ch_nx,
    input vl_in,
    input fsn,
    (* keep = "true", dont_touch = "true" *) output reg [3:0] v_o = 4'd0,
    (* keep = "true", dont_touch = "true" *) output reg [3:0] v2_o = 4'd0,
    (* keep = "true", dont_touch = "true" *) output reg [1:0] p_o = 2'd0,
    (* keep = "true", dont_touch = "true" *) output reg [1:0] p2_o = 2'd0,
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

    reg [1:0] qact = 2'd0;
    (* keep = "true", dont_touch = "true" *) reg s_r = 1'b0;
    (* keep = "true", dont_touch = "true" *) reg s_b = 1'b0;   // copy of s_r for dir logic
    reg fs_r = 1'b0;
    reg enc = 1'b0;
    (* keep = "true", dont_touch = "true" *) reg [3:0] ureg = 4'd0;    // feeds t1
    (* keep = "true", dont_touch = "true" *) reg [3:0] ureg_b = 4'd0;  // feeds the v_o subtract
    (* keep = "true", dont_touch = "true" *) reg [3:0] ureg_c = 4'd0;  // feeds the direction code
    (* keep = "true", dont_touch = "true" *) reg [1:0] xreg_c = 2'd0;  // feeds the direction code and eb
    reg [1:0] xreg = 2'd0;
    reg [AW-1:0] areg = {AW{1'b0}};

    function [3:0] tsum(input [1:0] c, input [3:0] x);
        integer r;
        begin
            r = c + ($signed({{28{x[3]}}, x})) - 3;
            tsum = r[3:0];
        end
    endfunction

    function [2:0] dmax(input [3:0] t1, input [3:0] t2, input sf);
        integer a, b, c, m;
        begin
            a = $signed({{28{t1[3]}}, t1});
            b = $signed({{28{t2[3]}}, t2});
            c = sf ? 2 : -1;
            m = a;
            if (b > m) m = b;
            if (c > m) m = c;
            dmax = m + 1;
        end
    endfunction

    function [3:0] dsub(input [2:0] dq, input [3:0] x);
        integer r;
        begin
            r = $signed({1'b0, dq}) - 1 - $signed({{28{x[3]}}, x});
            dsub = r[3:0];
        end
    endfunction

    function [1:0] gcode(input [2:0] dq, input [3:0] t);
        integer r;
        begin
            r = $signed({{28{t[3]}}, t}) - ($signed({1'b0, dq}) - 1) + 2;
            if (r < 0) r = 0;
            gcode = r[1:0];
        end
    endfunction

    wire [3:0] t1 = tsum(xreg, ureg);
    wire [3:0] t2 = tsum(pU_in, vU_in);
    wire [2:0] dq0 = dmax(t1, t2, s_r);

    wire zd = fs_r | zU_in;
    wire clamp = zd && (dq0 == 3'd0);
    wire [2:0] dq = clamp ? 3'd1 : dq0;

    // direction code uses its own copies of ureg / xreg so the loop copies stay lightly loaded
    wire [3:0] t1c = tsum(xreg_c, ureg_c);
    wire signed [3:0] t1s = t1c;
    wire signed [3:0] t2s = t2;
    wire signed [3:0] ss = s_b ? 4'sd2 : -4'sd1;
    wire ge = (t1s > ss);
    wire fw = (t2s > ss) && (t2s > t1s);
    wire [1:0] dir = clamp ? 2'd3 : (fw ? 2'd2 : (ge ? 2'd1 : 2'd0));

    wire eb = |xreg_c;
    wire fb = |pU2_in;

    assign tb_we = vl_in;
    assign tb_addr = areg;
    assign tb_data = {fb, eb, dir};

    wire [1:0] qn = fsn ? qnext : qact;

    // score tracking, one stage behind the loop
    reg fs_q = 1'b0;
    reg [HW-1:0] hacc = {HW{1'b0}};
    (* keep = "true", dont_touch = "true" *) reg [3:0] v_t = 4'd0;  // private copy of v_o for score tracking
    reg vl2 = 1'b0, en1 = 1'b0, en2 = 1'b0;
    reg [AW-1:0] a1 = {AW{1'b0}}, a2 = {AW{1'b0}};
    wire [HW-1:0] base = fs_q ? {HW{1'b0}} : hacc;
    wire [HW-1:0] hsum = base + {{(HW-4){v_t[3]}}, v_t};
    wire [4:0] nv = 5'd0 - {v_t[3], v_t};
    wire zeq = (base == {{(HW-5){nv[4]}}, nv});

    always @(posedge clk) begin
        qact <= qn;
        s_r <= (ch_nx == qn);
        s_b <= (ch_nx == qn);
        fs_r <= fsn;
        if (fsn) enc <= en_next;
        ureg <= fsn ? 4'd0 : dsub(dq, vU2_in);
        ureg_b <= fsn ? 4'd0 : dsub(dq, vU2_in);
        ureg_c <= fsn ? 4'd0 : dsub(dq, vU2_in);
        xreg <= fsn ? 2'd0 : gcode(dq, t1);
        xreg_c <= fsn ? 2'd0 : gcode(dq, t1);
        areg <= fsn ? tbase : areg + 1'b1;
        v_o <= dsub(dq, ureg_b);
        v2_o <= dsub(dq, ureg_b);
        v_t <= dsub(dq, ureg_b);
        p_o <= gcode(dq, t2);
        p2_o <= gcode(dq, t2);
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

`timescale 1ns/1ps

// v2: table-style logic. Every next-state value is a function of at most 7
// bits taken from registers: t1, t2 (6 inputs), d (9 inputs), then u, v,
// xcn, ycn (7 inputs each). No enable: rows past the end of the query only
// compute extra rows, and the array reads the score from the last real row.
module nw_pe #(parameter AW = 9) (
    input clk,
    input [1:0] qnext,
    input [3:0] ul_init,
    input [AW-1:0] tbase,
    input [3:0] vU_in,
    input [1:0] pU_in,
    input [1:0] ch_nx,
    input vl_in,
    input fsn,
    output reg [3:0] v_o = 4'd0,
    output reg [1:0] p_o = 2'd0,
    output reg [1:0] ch_o = 2'd0,
    output reg vl_o = 1'b0,
    output reg fs_o = 1'b0,
    output tb_we,
    output [AW-1:0] tb_addr,
    output [3:0] tb_data
);

    reg [1:0] qact = 2'd0;
    reg s_r = 1'b0;
    reg [3:0] ureg = 4'd0;
    reg [1:0] xreg = 2'd0;
    reg [AW-1:0] areg = {AW{1'b0}};

    // c + x - 3 as a 4-bit two's complement value (range -6 .. 4)
    function [3:0] tsum(input [1:0] c, input [3:0] x);
        integer r;
        begin
            r = c + ($signed({{28{x[3]}}, x})) - 3;
            tsum = r[3:0];
        end
    endfunction

    // max(s, t1, t2) + 1 (range 0 .. 5)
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

    // d - x with d = dq - 1 (4-bit two's complement)
    function [3:0] dsub(input [2:0] dq, input [3:0] x);
        integer r;
        begin
            r = $signed({1'b0, dq}) - 1 - $signed({{28{x[3]}}, x});
            dsub = r[3:0];
        end
    endfunction

    // gap code: max(t - d + 2, 0), always 0 .. 2
    function [1:0] gcode(input [2:0] dq, input [3:0] t);
        integer r;
        begin
            r = $signed({{28{t[3]}}, t}) - ($signed({1'b0, dq}) - 1) + 2;
            if (r < 0) r = 0;
            gcode = r[1:0];
        end
    endfunction

    (* keep = "true" *) wire [3:0] t1 = tsum(xreg, ureg);
    (* keep = "true" *) wire [3:0] t2 = tsum(pU_in, vU_in);
    (* keep = "true" *) wire [2:0] dq = dmax(t1, t2, s_r);

    wire signed [3:0] t1s = t1;
    wire signed [3:0] t2s = t2;
    wire signed [3:0] ss = s_r ? 4'sd2 : -4'sd1;
    wire ge = (t1s > ss);
    wire fw = (t2s > ss) && (t2s > t1s);
    wire [1:0] dir = fw ? 2'd2 : (ge ? 2'd1 : 2'd0);

    wire eb = |xreg;
    wire fb = |pU_in;

    assign tb_we = vl_in;
    assign tb_addr = areg;
    assign tb_data = {fb, eb, dir};

    wire [1:0] qn = fsn ? qnext : qact;

    always @(posedge clk) begin
        qact <= qn;
        s_r <= (ch_nx == qn);
        ureg <= fsn ? ul_init : dsub(dq, vU_in);
        xreg <= fsn ? 2'd0 : gcode(dq, t1);
        areg <= fsn ? tbase : areg + 1'b1;
        v_o <= dsub(dq, ureg);
        p_o <= gcode(dq, t2);
        ch_o <= ch_nx;
        vl_o <= vl_in;
        fs_o <= fsn;
    end

endmodule

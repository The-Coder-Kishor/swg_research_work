`timescale 1ns/1ps

// v1: first-column state is loaded one cycle ahead (fsn = "next cycle is the
// first column"), so the recurrence logic has no fs mux in front of it.
// ch_nx is the reference character the PE will see next cycle; s is
// registered. PE 0 uses the array's registers as its lookahead, which delays
// the whole chain by one cycle.
module nw_pe #(parameter AW = 9) (
    input clk,
    input [1:0] qnext,
    input en_next,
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
    reg enc = 1'b0;
    reg s_r = 1'b0;
    reg [3:0] ureg = 4'd0;
    reg [1:0] xreg = 2'd0;
    reg [AW-1:0] areg = {AW{1'b0}};

    wire eb = |xreg;
    wire fb = |pU_in;

    wire signed [5:0] xe = $signed({4'b0000, xreg}) - 6'sd3;
    wire signed [5:0] yf = $signed({4'b0000, pU_in}) - 6'sd3;
    wire signed [5:0] uLs = $signed({{2{ureg[3]}}, ureg});
    wire signed [5:0] vUs = $signed({{2{vU_in[3]}}, vU_in});
    wire signed [5:0] s = s_r ? 6'sd2 : -6'sd1;

    wire signed [5:0] t1 = xe + uLs;
    wire signed [5:0] t2 = yf + vUs;
    wire ge = (t1 > s);
    wire fw = (t2 > s) && (t2 > t1);
    wire signed [5:0] d = fw ? t2 : (ge ? t1 : s);

    wire signed [5:0] u = d - vUs;
    wire signed [5:0] v = d - uLs;
    wire signed [5:0] xn = xe - v - 6'sd1;
    wire signed [5:0] yn = yf - u - 6'sd1;
    wire [1:0] xcn = (xn > -6'sd3) ? (xn[1:0] + 2'd3) : 2'd0;
    wire [1:0] ycn = (yn > -6'sd3) ? (yn[1:0] + 2'd3) : 2'd0;

    wire [1:0] dir = fw ? 2'd2 : (ge ? 2'd1 : 2'd0);

    assign tb_we = vl_in & enc;
    assign tb_addr = areg;
    assign tb_data = {fb, eb, dir};

    wire [1:0] qn = fsn ? qnext : qact;

    always @(posedge clk) begin
        qact <= qn;
        enc <= fsn ? en_next : enc;
        s_r <= (ch_nx == qn);
        ureg <= fsn ? ul_init : u[3:0];
        xreg <= fsn ? 2'd0 : xcn;
        areg <= fsn ? tbase : areg + 1'b1;
        v_o <= enc ? v[3:0] : vU_in;
        p_o <= enc ? ycn : pU_in;
        ch_o <= ch_nx;
        vl_o <= vl_in;
        fs_o <= fsn;
    end

endmodule

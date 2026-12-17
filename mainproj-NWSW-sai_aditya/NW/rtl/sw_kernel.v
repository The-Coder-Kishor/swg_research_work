`timescale 1ns/1ps

module sw_kernel #(
    parameter P = 50,
    parameter NA = 90,
    parameter MAXN = 256,
    parameter MAXS = 4,
    parameter FD = 3,
    parameter NBRAM = 0,
    parameter WB = 256
) (
    input ap_clk,
    input ap_rst_n,
    input [WB-1:0] s_axis_tdata,
    input [WB/8-1:0] s_axis_tkeep,
    input [WB/8-1:0] s_axis_tstrb,
    input s_axis_tlast,
    input s_axis_tvalid,
    output s_axis_tready,
    output [511:0] m_axis_tdata,
    output [63:0] m_axis_tkeep,
    output [63:0] m_axis_tstrb,
    output m_axis_tlast,
    output m_axis_tvalid,
    input m_axis_tready
);

    sw_axis #(.P(P), .NA(NA), .MAXN(MAXN), .MAXS(MAXS), .FD(FD), .OB(512), .NBRAM(NBRAM), .WB(WB)) core (
        .ap_clk(ap_clk),
        .s_axis_tdata(s_axis_tdata), .s_axis_tvalid(s_axis_tvalid), .s_axis_tready(s_axis_tready),
        .m_axis_tdata(m_axis_tdata), .m_axis_tvalid(m_axis_tvalid), .m_axis_tready(m_axis_tready), .m_axis_tlast(m_axis_tlast)
    );

    assign m_axis_tkeep = {64{1'b1}};
    assign m_axis_tstrb = {64{1'b1}};

endmodule

`timescale 1ns/1ps

module sw_axis #(
    parameter P = 25,
    parameter NA = 4,
    parameter MAXN = 256,
    parameter MAXS = 8,
    parameter FD = 3,
    parameter GSZ = 8,
    parameter OB = 512,
    parameter DEPTH = 16,
    parameter NBRAM = 0,
    parameter WB = 128
) (
    input ap_clk,
    input [WB-1:0] s_axis_tdata,
    input s_axis_tvalid,
    output s_axis_tready,
    output reg [OB-1:0] m_axis_tdata = {OB{1'b0}},
    output reg m_axis_tvalid = 1'b0,
    input m_axis_tready,
    output reg m_axis_tlast = 1'b0
);

    localparam RW = (((2 * (MAXS * P + MAXN)) + 63) / 64 * 64) + 63;
    localparam NB = (RW + OB - 1) / OB;
    localparam BW = (NB > 1) ? $clog2(NB) : 1;
    localparam PW = $clog2(DEPTH);
    localparam CW = $clog2(DEPTH + 1);

    wire r_valid;
    wire [RW-1:0] r_data;
    reg r_ready = 1'b1;

    sw_top #(.P(P), .NA(NA), .MAXN(MAXN), .MAXS(MAXS), .FD(FD), .GSZ(GSZ), .NBRAM(NBRAM), .WB(WB)) core (
        .clk(ap_clk),
        .s_valid(s_axis_tvalid), .s_ready(s_axis_tready), .s_data(s_axis_tdata),
        .r_ready(r_ready), .r_valid(r_valid), .r_data(r_data)
    );

    reg [NB*OB-1:0] ff [0:DEPTH-1];
    reg [PW-1:0] wp = {PW{1'b0}}, rp = {PW{1'b0}};
    reg [CW-1:0] cnt = {CW{1'b0}};
    reg [BW-1:0] beat = {BW{1'b0}};

    wire load = (!m_axis_tvalid || m_axis_tready) && (cnt != {CW{1'b0}});
    wire last_beat = (beat == NB - 1);
    wire pop = load && last_beat;
    wire [NB*OB-1:0] cur = ff[rp];

    always @(posedge ap_clk) begin
        r_ready <= (cnt <= DEPTH - 8);
        if (r_valid) begin
            ff[wp] <= {{(NB*OB-RW){1'b0}}, r_data};
            wp <= (wp == DEPTH - 1) ? {PW{1'b0}} : wp + 1'b1;
        end
        cnt <= cnt + (r_valid ? 1'b1 : 1'b0) - (pop ? 1'b1 : 1'b0);
        if (m_axis_tready) m_axis_tvalid <= 1'b0;
        if (load) begin
            m_axis_tvalid <= 1'b1;
            m_axis_tdata <= cur[beat*OB +: OB];
            m_axis_tlast <= last_beat;
            if (last_beat) begin
                beat <= {BW{1'b0}};
                rp <= (rp == DEPTH - 1) ? {PW{1'b0}} : rp + 1'b1;
            end else beat <= beat + 1'b1;
        end
    end

endmodule

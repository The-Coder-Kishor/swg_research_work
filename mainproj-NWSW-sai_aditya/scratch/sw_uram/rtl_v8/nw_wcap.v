`timescale 1ns/1ps

// Capture register with a second pipeline stage. The source mux and the long
// wire to the capture registers now get two cycles: r1 samples the selected
// source, r copies r1 one cycle later. done follows r, so it is also one cycle
// later than before. All users wait for done, so only latency changes.
module nw_wcap #(
    parameter W = 1024,
    parameter NSRC = 8,
    parameter SEGW = 64
) (
    input clk,
    input go,
    input [((NSRC > 1) ? $clog2(NSRC) : 1)-1:0] sel,
    input [NSRC*W-1:0] src,
    output [W-1:0] dat,
    output done
);

    localparam SELW = (NSRC > 1) ? $clog2(NSRC) : 1;
    localparam NSEG = (W + SEGW - 1) / SEGW;

    (* dont_touch = "true" *) reg [NSEG-1:0] cap = {NSEG{1'b0}};
    (* dont_touch = "true" *) reg [NSEG-1:0] capq = {NSEG{1'b0}};
    (* dont_touch = "true" *) reg [NSEG*SELW-1:0] selr = {(NSEG*SELW){1'b0}};
    reg go_q = 1'b0;
    reg done_r = 1'b0;
    reg done_r2 = 1'b0;

    always @(posedge clk) begin
        cap <= {NSEG{go}};
        capq <= cap;
        selr <= {NSEG{sel}};
        go_q <= go;
        done_r <= go_q;
        done_r2 <= done_r;
    end

    assign done = done_r2;

    genvar s;
    generate
        for (s = 0; s < NSEG; s = s + 1) begin : seg
            localparam SW = (s == NSEG - 1) ? (W - (NSEG - 1) * SEGW) : SEGW;
            (* dont_touch = "true" *) reg [SW-1:0] r1 = {SW{1'b0}};
            reg [SW-1:0] r = {SW{1'b0}};
            wire [SELW-1:0] sl = selr[s*SELW +: SELW];
            always @(posedge clk) begin
                if (cap[s]) r1 <= src[sl * W + s * SEGW +: SW];
                if (capq[s]) r <= r1;
            end
            assign dat[s*SEGW +: SW] = r;
        end
    endgenerate

endmodule

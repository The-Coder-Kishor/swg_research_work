`timescale 1ns/1ps

// Wide capture register with an NSRC-way source mux.
//
// Timing contract (same meaning as the single-tier version it replaces):
//   go and sel are driven together by the caller and held until done.
//   done rises in the same cycle in which dat shows the captured source.
//   Latency go -> done is CT + 1 + OREL cycles, CT = 3 control tiers
//   (the single-tier version was 2 cycles).
//
// The control path is a small fan-out tree so that no register drives more
// than about 16 loads and each copy can sit next to the bits it controls:
//   tier A  NQ copies of go/sel            (each feeds NSEG/NQ segments)
//   tier B  one copy per 64-bit segment    (each feeds REPS sub-blocks)
//   tier C  one copy per sub-block         (each feeds SEGW/REPS bits)
// The captured data is stored in sub-blocks of SEGW/REPS bits. dat can be
// delayed by OREL relay registers; done is delayed by the same OREL cycles.
module nw_wcap #(
    parameter W = 1024,
    parameter NSRC = 8,
    parameter SEGW = 64,
    parameter REPS = 4,
    parameter OREL = 0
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
    localparam SUBW = (SEGW + REPS - 1) / REPS;
    localparam NQ = (NSEG < 4) ? NSEG : 4;

    // tier A
    (* dont_touch = "true" *) reg [NQ-1:0] go_a = {NQ{1'b0}};
    (* dont_touch = "true" *) reg [NQ*SELW-1:0] sel_a = {(NQ*SELW){1'b0}};

    reg go_q1 = 1'b0, go_q2 = 1'b0, go_q3 = 1'b0;
    reg [OREL:0] dpipe = {(OREL+1){1'b0}};

    always @(posedge clk) begin
        go_a <= {NQ{go}};
        sel_a <= {NQ{sel}};
        go_q1 <= go;
        go_q2 <= go_q1;
        go_q3 <= go_q2;
        dpipe <= {dpipe, go_q3};
    end

    assign done = dpipe[OREL];

    wire [W-1:0] r_all;

    genvar s, rr, o;
    generate
        for (s = 0; s < NSEG; s = s + 1) begin : seg
            localparam SW = (s == NSEG - 1) ? (W - (NSEG - 1) * SEGW) : SEGW;
            localparam QI = (s * NQ) / NSEG;

            // tier B
            (* dont_touch = "true" *) reg cap_b = 1'b0;
            (* dont_touch = "true" *) reg [SELW-1:0] sel_b = {SELW{1'b0}};
            always @(posedge clk) begin
                cap_b <= go_a[QI];
                sel_b <= sel_a[QI*SELW +: SELW];
            end

            for (rr = 0; rr < REPS; rr = rr + 1) begin : sub
                localparam LO = rr * SUBW;
                localparam HI = (LO + SUBW < SW) ? (LO + SUBW) : SW;
                if (LO < SW) begin : used
                    localparam WID = HI - LO;
                    // tier C
                    (* dont_touch = "true" *) reg cap = 1'b0;
                    (* dont_touch = "true" *) reg [SELW-1:0] selr = {SELW{1'b0}};
                    reg [WID-1:0] r = {WID{1'b0}};
                    always @(posedge clk) begin
                        cap <= cap_b;
                        selr <= sel_b;
                        if (cap) r <= src[selr * W + s * SEGW + LO +: WID];
                    end
                    assign r_all[s*SEGW + LO +: WID] = r;
                end
            end
        end
    endgenerate

    // output relay stages (data and done delayed together)
    wire [W*(OREL+1)-1:0] st;
    assign st[0 +: W] = r_all;

    generate
        for (o = 0; o < OREL; o = o + 1) begin : orl
            (* shreg_extract = "no" *) reg [W-1:0] q = {W{1'b0}};
            always @(posedge clk) q <= st[o*W +: W];
            assign st[(o+1)*W +: W] = q;
        end
    endgenerate

    assign dat = st[OREL*W +: W];

endmodule

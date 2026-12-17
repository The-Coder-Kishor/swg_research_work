`timescale 1ns/1ps

module sw_top #(
    parameter P = 25,
    parameter NA = 4,
    parameter MAXN = 256,
    parameter MAXS = 8,
    parameter FD = 3,
    parameter GSZ = 8,
    parameter RLY = 3,
    parameter REPS = 4,
    parameter GREL = 2,
    parameter OREL2 = 1,
    parameter RA = 2,
    // units NA-NBRAM .. NA-1 keep their traceback memory in BRAM, the rest in URAM
    parameter NBRAM = 0,
    parameter WB = 128
) (
    input clk,
    input s_valid,
    output s_ready,
    input [WB-1:0] s_data,
    input r_ready,
    output r_valid,
    output [(((2 * (MAXS * P + MAXN)) + 63) / 64 * 64) + 63 - 1:0] r_data
);

    localparam AIDW = (NA > 1) ? $clog2(NA) : 1;
    localparam RW = (((2 * (MAXS * P + MAXN)) + 63) / 64 * 64) + 63;
    localparam NG = (NA + GSZ - 1) / GSZ;
    localparam LSW = $clog2(GSZ);
    localparam LG = (NG > 1) ? $clog2(NG) : 1;
    localparam D_HDR = 1'b0, D_BODY = 1'b1;

    reg dstate = D_HDR;
    reg [AIDW-1:0] rr = {AIDW{1'b0}}, cur = {AIDW{1'b0}};
    reg [12:0] remain = 13'd0;
    reg [1:0] cred [0:NA-1];

    wire [NA-1:0] bf;
    reg [NA-1:0] bf_q = {NA{1'b0}};

    wire [12:0] hS = s_data[54:42];
    localparam RSH = $clog2(WB / 2);
    wire [12:0] hn = s_data[25:13];
    wire [12:0] hR = (hn >> RSH) + (((hn & ((13'd1 << RSH) - 13'd1)) != 13'd0) ? 13'd1 : 13'd0);
    // packed input (rtl_v12): stripe 0 rides in the header beat, then two stripes per beat
    wire [12:0] hbeats = {1'b0, hS[12:1]} + hR;

    reg rdy = 1'b0;
    reg okA = 1'b0;
    reg [AIDW-1:0] okA_rr = {AIDW{1'b0}};
    reg hf_q = 1'b0;
    reg [AIDW-1:0] rr_q = {AIDW{1'b0}};

    assign s_ready = rdy;
    wire fire = s_valid && rdy;
    wire hdr_fire = fire && (dstate == D_HDR);

    wire [NA-1:0] cv_w;
    wire [NA*AIDW-1:0] cdest_w;
    wire [NA*WB-1:0] cdata_w;

    always @(posedge clk) begin
        bf_q <= bf;
        okA <= (cred[rr] != 2'd0);
        okA_rr <= rr;
        hf_q <= hdr_fire;
        rr_q <= rr;
        if (dstate == D_HDR) begin
            if (hdr_fire) rdy <= (hbeats != 13'd0);
            else rdy <= okA && (okA_rr == rr);
        end else begin
            // last body beat: with more than one unit the next header goes to a different unit
            // (rr != cur), so it can be accepted in the next cycle when okA is already valid for rr.
            if (fire && remain == 13'd1) rdy <= (NA > 1) && okA && (okA_rr == rr);
        end
        if (fire) begin
            if (dstate == D_HDR) begin
                cur <= rr;
                remain <= hbeats;
                rr <= (rr == NA - 1) ? {AIDW{1'b0}} : rr + 1'b1;
                if (hbeats != 13'd0) dstate <= D_BODY;
            end else begin
                remain <= remain - 13'd1;
                if (remain == 13'd1) dstate <= D_HDR;
            end
        end
    end

    genvar a, ai;
    generate
        for (a = 0; a < NA; a = a + 1) begin : stage
            reg v = 1'b0;
            reg [AIDW-1:0] dest = {AIDW{1'b0}};
            reg [WB-1:0] data = {WB{1'b0}};
            if (a == 0) begin : head
                always @(posedge clk) begin
                    v <= fire;
                    data <= s_data;
                    dest <= (dstate == D_HDR) ? rr : cur;
                end
            end else begin : body
                always @(posedge clk) begin
                    v <= cv_w[a-1];
                    data <= cdata_w[(a-1)*WB +: WB];
                    dest <= cdest_w[(a-1)*AIDW +: AIDW];
                end
            end
            assign cv_w[a] = v;
            assign cdata_w[a*WB +: WB] = data;
            assign cdest_w[a*AIDW +: AIDW] = dest;
        end
    endgenerate

    // Narrow result path (rtl_v11): unit -> 32-bit group bus -> group LUTRAM -> 256-bit top bus.
    // The result format at r_data is unchanged.
    wire [NA-1:0] res_v, res_ov, res_ol;
    wire [NA*32-1:0] res_ow;
    wire [NA-1:0] rv_q, ov_q, ol_q;
    wire [NA*32-1:0] ow_q;
    wire [NG*GSZ-1:0] grant_w;
    wire [NG*GSZ-1:0] rv_p = {{(NG*GSZ-NA){1'b0}}, rv_q};
    wire [NG*GSZ-1:0] ov_p = {{(NG*GSZ-NA){1'b0}}, ov_q};
    wire [NG*GSZ-1:0] ol_p = {{(NG*GSZ-NA){1'b0}}, ol_q};
    wire [NG*GSZ*32-1:0] ow_p = {{((NG*GSZ-NA)*32){1'b0}}, ow_q};

    generate
        for (a = 0; a < NA; a = a + 1) begin : units
            initial cred[a] = 2'd2;
            wire dec = hf_q && (rr_q == a);
            always @(posedge clk) begin
                if (dec && !bf_q[a]) cred[a] <= cred[a] - 2'd1;
                else if (!dec && bf_q[a]) cred[a] <= cred[a] + 2'd1;
            end
            // grant relay
            wire [RA:0] aw;
            assign aw[0] = grant_w[a];
            for (ai = 0; ai < RA; ai = ai + 1) begin : arl
                (* shreg_extract = "no", dont_touch = "true" *) reg q = 1'b0;
                always @(posedge clk) q <= aw[ai];
                assign aw[ai+1] = q;
            end
            sw_unit #(.P(P), .MAXN(MAXN), .MAXS(MAXS), .FD(FD), .ID(a), .AIDW(AIDW), .RLY(RLY), .REPS(REPS), .MEM_URAM((a >= NA - NBRAM) ? 0 : 1), .WB(WB)) u (
                .clk(clk),
                .b_valid(cv_w[a]), .b_dest(cdest_w[a*AIDW +: AIDW]), .b_data(cdata_w[a*WB +: WB]),
                .res_grant(aw[RA]), .bank_free(bf[a]), .res_v(res_v[a]),
                .res_ov(res_ov[a]), .res_ol(res_ol[a]), .res_ow(res_ow[a*32 +: 32])
            );
            // unit -> group relays
            (* shreg_extract = "no" *) reg rv1 = 1'b0, rv2 = 1'b0, v1 = 1'b0, v2 = 1'b0, l1 = 1'b0, l2 = 1'b0;
            (* shreg_extract = "no" *) reg [31:0] w1 = 32'd0, w2 = 32'd0;
            always @(posedge clk) begin
                rv1 <= res_v[a]; rv2 <= rv1;
                v1 <= res_ov[a]; v2 <= v1;
                l1 <= res_ol[a]; l2 <= l1;
                w1 <= res_ow[a*32 +: 32]; w2 <= w1;
            end
            assign rv_q[a] = rv2;
            assign ov_q[a] = v2;
            assign ol_q[a] = l2;
            assign ow_q[a*32 +: 32] = w2;
        end
    endgenerate

    wire [NG-1:0] gv_w, lv_w;
    wire [NG*256-1:0] lw_w;
    reg [NG-1:0] take_r = {NG{1'b0}};

    genvar g;
    generate
        for (g = 0; g < NG; g = g + 1) begin : grp
            (* shreg_extract = "no" *) reg take_q = 1'b0, lv_q = 1'b0;
            (* shreg_extract = "no" *) reg [255:0] lw_q = 256'd0;
            wire lv_i;
            wire [255:0] lw_i;
            sw_rgrp #(.GSZ(GSZ)) rg (
                .clk(clk), .res_v(rv_p[g*GSZ +: GSZ]), .grant(grant_w[g*GSZ +: GSZ]),
                .ov(ov_p[g*GSZ +: GSZ]), .ol(ol_p[g*GSZ +: GSZ]), .ow(ow_p[g*GSZ*32 +: GSZ*32]),
                .gv(gv_w[g]), .take(take_q), .lv(lv_i), .lw(lw_i)
            );
            always @(posedge clk) begin
                take_q <= take_r[g];
                lv_q <= lv_i;
                lw_q <= lw_i;
            end
            assign lv_w[g] = lv_q;
            assign lw_w[g*256 +: 256] = lw_q;
        end
    endgenerate

    reg or_v;
    reg [255:0] or_w;
    integer gi;
    always @* begin
        or_v = 1'b0;
        or_w = 256'd0;
        for (gi = 0; gi < NG; gi = gi + 1) begin
            or_v = or_v | lv_w[gi];
            or_w = or_w | lw_w[gi*256 +: 256];
        end
    end

    reg [LG-1:0] gp = {LG{1'b0}};
    reg [2:0] gap = 3'd0;
    reg tv = 1'b0;
    reg [255:0] tw = 256'd0;
    reg [1:0] lc = 2'd0;
    reg [1023:0] asm = 1024'd0;
    reg rvalid_r = 1'b0;

    always @(posedge clk) begin
        take_r <= {NG{1'b0}};
        tv <= or_v;
        tw <= or_w;
        rvalid_r <= 1'b0;
        if (tv) begin
            asm[lc*256 +: 256] <= tw;
            lc <= lc + 2'd1;
            if (lc == 2'd3) rvalid_r <= 1'b1;
        end
        // pipelined take: a result is 4 beats on the OR bus, so a new take every 4 cycles keeps the bus
        // full (the old code waited for the whole result to land, about 12 cycles per pair)
        if (gap != 3'd0) gap <= gap - 3'd1;
        if (gap == 3'd0 && r_ready && gv_w[gp]) begin
            take_r[gp] <= 1'b1;
            gap <= 3'd3;
        end
        gp <= (gp == NG - 1) ? {LG{1'b0}} : gp + 1'b1;
    end

    assign r_valid = rvalid_r;
    // {end_j, end_i, opbuf[959:0], nops, score, tag}
    assign r_data = {asm[62:54], asm[53:45], asm[1023:64], asm[44:32], asm[31:0]};

endmodule

// One group of GSZ units: takes one result at a time over a 32-bit bus, aligns the ops to the
// top of the 960-bit field, stores the result in LUTRAM and hands it to the top as 4 x 256 bits.
module sw_rgrp #(
    parameter GSZ = 8
) (
    input clk,
    input [GSZ-1:0] res_v,
    output reg [GSZ-1:0] grant = {GSZ{1'b0}},
    input [GSZ-1:0] ov,
    input [GSZ-1:0] ol,
    input [GSZ*32-1:0] ow,
    output gv,
    input take,
    output reg lv = 1'b0,
    output reg [255:0] lw = 256'd0
);
    localparam LSW = $clog2(GSZ);

    // arbitration; ackp[i]: unit i was granted and its rv has not dropped yet
    reg [LSW-1:0] lsp = {LSW{1'b0}};
    reg busy = 1'b0, full = 1'b0, rdg = 1'b0;
    reg [GSZ-1:0] ackp = {GSZ{1'b0}};

    // merged input
    reg or_v;
    reg or_l;
    reg [31:0] or_w;
    integer ui;
    always @* begin
        or_v = 1'b0; or_l = 1'b0; or_w = 32'd0;
        for (ui = 0; ui < GSZ; ui = ui + 1) begin
            or_v = or_v | ov[ui];
            or_l = or_l | ol[ui];
            or_w = or_w | ow[ui*32 +: 32];
        end
    end
    reg iv = 1'b0, il = 1'b0;
    reg [31:0] iw = 32'd0;

    // receive and align
    reg [1:0] ph = 2'd0;
    reg [8:0] n9 = 9'd0;
    reg [3:0] sh = 4'd0;
    reg [5:0] kn = 6'd0;
    reg [4:0] wst = 5'd0, wn = 5'd0;
    reg dfirst = 1'b0;
    reg [31:0] prev = 32'd0;
    wire [4:0] a0 = dfirst ? wst : wn;

    reg p1v = 1'b0, p1l = 1'b0, p2v = 1'b0, p2l = 1'b0, p3v = 1'b0, p3l = 1'b0;
    reg [4:0] p1a = 5'd0, p2a = 5'd0, p3a = 5'd0;
    reg [3:0] p1s = 4'd0;
    reg [1:0] p2s = 2'd0;
    reg [63:0] p1x = 64'd0, p2x = 64'd0;
    reg [31:0] p3w = 32'd0;
    wire [63:0] p3shift = p2x << (2 * p2s);

    // result store: 8 banks of 4 x 32 bits, so one line (256 bits) reads in one cycle
    reg [1:0] rl = 2'd0;
    wire [255:0] rline;
    genvar b;
    generate
        for (b = 0; b < 8; b = b + 1) begin : bank
            (* ram_style = "distributed" *) reg [31:0] m [0:3];
            always @(posedge clk) if (p3v && p3a[2:0] == b) m[p3a[4:3]] <= p3w;
            assign rline[b*32 +: 32] = m[rl];
        end
    endgenerate

    assign gv = full & ~rdg;

    always @(posedge clk) begin
        grant <= {GSZ{1'b0}};
        ackp <= ackp & res_v;
        if (!busy && !full && res_v[lsp] && !ackp[lsp] && !grant[lsp]) begin
            grant[lsp] <= 1'b1;
            ackp[lsp] <= 1'b1;
            busy <= 1'b1;
        end
        lsp <= lsp + 1'b1;

        iv <= or_v;
        il <= or_l;
        iw <= or_w;

        kn <= ({1'b0, n9} + 10'd15) >> 4;
        wst <= 6'd32 - kn;

        p1v <= iv;
        p1l <= iv & il;
        p1a <= (ph == 2'd0) ? 5'd0 : (ph == 2'd1) ? 5'd1 : a0;
        p1s <= (ph == 2'd2) ? sh : 4'd0;
        p1x <= {iw, (ph == 2'd2) ? prev : 32'd0};
        if (iv) begin
            if (ph == 2'd0) ph <= 2'd1;
            else if (ph == 2'd1) begin
                ph <= 2'd2;
                n9 <= iw[8:0];
                sh <= 4'd0 - iw[3:0];
                dfirst <= 1'b1;
                prev <= 32'd0;
            end else begin
                prev <= iw;
                wn <= a0 + 5'd1;
                dfirst <= 1'b0;
            end
            if (il) ph <= 2'd0;
        end

        p2v <= p1v; p2l <= p1l; p2a <= p1a;
        p2s <= p1s[1:0];
        p2x <= p1x << (8 * p1s[3:2]);
        p3v <= p2v; p3l <= p2l; p3a <= p2a;
        p3w <= p3shift[63:32];
        if (p3l) full <= 1'b1;

        lv <= 1'b0;
        lw <= 256'd0;
        if (take) begin
            rdg <= 1'b1;
            rl <= 2'd0;
        end
        if (rdg) begin
            lv <= 1'b1;
            lw <= rline;
            rl <= rl + 2'd1;
            if (rl == 2'd3) begin
                rdg <= 1'b0;
                full <= 1'b0;
                busy <= 1'b0;
            end
        end
    end
endmodule

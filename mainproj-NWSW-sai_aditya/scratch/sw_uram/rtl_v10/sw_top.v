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
    parameter RA = 2
) (
    input clk,
    input s_valid,
    output s_ready,
    input [127:0] s_data,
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
    wire [12:0] hR = {6'd0, s_data[25:19]} + {12'd0, |s_data[18:13]};
    wire [12:0] hbeats = hS + hR;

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
    wire [NA*128-1:0] cdata_w;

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
            if (fire && remain == 13'd1) rdy <= 1'b0;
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
            reg [127:0] data = 128'd0;
            if (a == 0) begin : head
                always @(posedge clk) begin
                    v <= fire;
                    data <= s_data;
                    dest <= (dstate == D_HDR) ? rr : cur;
                end
            end else begin : body
                always @(posedge clk) begin
                    v <= cv_w[a-1];
                    data <= cdata_w[(a-1)*128 +: 128];
                    dest <= cdest_w[(a-1)*AIDW +: AIDW];
                end
            end
            assign cv_w[a] = v;
            assign cdata_w[a*128 +: 128] = data;
            assign cdest_w[a*AIDW +: AIDW] = dest;
        end
    endgenerate

    wire [NA-1:0] res_v;
    wire [NA*RW-1:0] res_dat;
    wire [NG*GSZ-1:0] res_v_p = {{(NG*GSZ-NA){1'b0}}, res_v};
    wire [NG*GSZ*RW-1:0] res_dat_p = {{((NG*GSZ-NA)*RW){1'b0}}, res_dat};
    wire [NG-1:0] gv_w;
    wire [NG*RW-1:0] gdat_w;
    wire [NG-1:0] gtake;
    wire [NG*GSZ-1:0] lack_w;

    generate
        for (a = 0; a < NA; a = a + 1) begin : units
            initial cred[a] = 2'd2;
            wire dec = hf_q && (rr_q == a);
            always @(posedge clk) begin
                if (dec && !bf_q[a]) cred[a] <= cred[a] - 2'd1;
                else if (!dec && bf_q[a]) cred[a] <= cred[a] + 2'd1;
            end
            // res_ack comes from the group capture logic, far from the unit: RA
            // relay registers. The unit's rv therefore drops RA cycles later;
            // the group FSM tracks that with ackp (see grp) so it cannot start
            // a second capture from the same unit while rv is still high.
            wire [RA:0] aw;
            assign aw[0] = lack_w[a];
            for (ai = 0; ai < RA; ai = ai + 1) begin : arl
                (* shreg_extract = "no", dont_touch = "true" *) reg q = 1'b0;
                always @(posedge clk) q <= aw[ai];
                assign aw[ai+1] = q;
            end
            sw_unit #(.P(P), .MAXN(MAXN), .MAXS(MAXS), .FD(FD), .ID(a), .AIDW(AIDW), .RLY(RLY), .REPS(REPS)) u (
                .clk(clk),
                .b_valid(cv_w[a]), .b_dest(cdest_w[a*AIDW +: AIDW]), .b_data(cdata_w[a*128 +: 128]),
                .res_ack(aw[RA]), .bank_free(bf[a]), .res_v(res_v[a]), .res_dat(res_dat[a*RW +: RW])
            );
        end
    endgenerate

    genvar g;
    generate
        for (g = 0; g < NG; g = g + 1) begin : grp
            reg [LSW-1:0] lsp = {LSW{1'b0}};
            reg busy = 1'b0;
            reg gv = 1'b0;
            reg go = 1'b0;
            reg [LSW-1:0] sel = {LSW{1'b0}};
            reg [GSZ-1:0] lack = {GSZ{1'b0}};
            wire cdone;
            reg [GSZ-1:0] ackp = {GSZ{1'b0}};
            nw_wcap #(.W(RW), .NSRC(GSZ), .REPS(REPS), .OREL(GREL)) cap (
                .clk(clk), .go(go), .sel(sel),
                .src(res_dat_p[g*GSZ*RW +: GSZ*RW]),
                .dat(gdat_w[g*RW +: RW]), .done(cdone)
            );
            always @(posedge clk) begin
                lack <= {GSZ{1'b0}};
                go <= 1'b0;
                // ackp[i]: unit i has been acknowledged but its rv has not dropped yet
                ackp <= ackp & res_v_p[g*GSZ +: GSZ];
                if (gtake[g]) gv <= 1'b0;
                if (cdone) begin
                    gv <= 1'b1;
                    busy <= 1'b0;
                    lack[sel] <= 1'b1;
                    ackp[sel] <= 1'b1;
                end else if (!busy && !gv && res_v_p[g*GSZ + lsp] && !lack[lsp] && !ackp[lsp]) begin
                    go <= 1'b1;
                    sel <= lsp;
                    busy <= 1'b1;
                end
                lsp <= lsp + 1'b1;
            end
            assign gv_w[g] = gv;
            assign lack_w[g*GSZ +: GSZ] = lack;
        end
    endgenerate

    reg [LG-1:0] gp = {LG{1'b0}};
    reg busy2 = 1'b0;
    reg go2 = 1'b0;
    reg [LG-1:0] sel2 = {LG{1'b0}};
    reg [NG-1:0] gtake_r = {NG{1'b0}};
    assign gtake = gtake_r;
    wire cdone2;

    nw_wcap #(.W(RW), .NSRC(NG), .REPS(REPS), .OREL(OREL2)) cap2 (
        .clk(clk), .go(go2), .sel(sel2), .src(gdat_w), .dat(r_data), .done(cdone2)
    );
    assign r_valid = cdone2;

    always @(posedge clk) begin
        gtake_r <= {NG{1'b0}};
        go2 <= 1'b0;
        if (cdone2) begin
            busy2 <= 1'b0;
            gtake_r[sel2] <= 1'b1;
        end else if (!busy2 && r_ready && gv_w[gp] && !gtake_r[gp]) begin
            go2 <= 1'b1;
            sel2 <= gp;
            busy2 <= 1'b1;
        end
        gp <= (gp == NG - 1) ? {LG{1'b0}} : gp + 1'b1;
    end

endmodule

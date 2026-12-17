import re,os
R=os.path.expanduser('~/uram/swstub/rtl/')
EXPR='(((2 * (MAXS * P + MAXN)) + 63) / 64 * 64) + 63'
for fn in ('sw_top.v','sw_axis.v'):
    s=open(R+fn,newline='').read(); assert EXPR in s,fn
    s=s.replace(EXPR,'95'); open(R+fn,'w',newline='\n').write(s)
s=open(R+'sw_unit.v',newline='').read()
assert EXPR in s
s=s.replace(EXPR,'95')
a='    localparam OPSW = (((2 * (MAXS * P + MAXN)) + 63) / 64 * 64);\n'
assert a in s
s=s.replace(a,'    localparam OPSW = 32;  // TIMING STUB: not functional\n')
a='    localparam NSEG = OPSW / SEGW;\n'
assert a in s
s=s.replace(a,'    localparam NSEG = 1;\n')
i=s.index('    // fan-out tier 2 (continued)'); j=s.index('    // a_done delayed by DN cycles')
new='''    // TIMING STUB: models the proposed narrow result store (32x32 LUTRAM, 32-bit read word)
    reg [29:0] asm = 30'd0;
    reg [3:0] ac = 4'd0;
    reg [4:0] wa = 5'd0, ra = 5'd0;
    reg we = 1'b0;
    reg [31:0] wd = 32'd0, rq = 32'd0;
    (* ram_style = "distributed" *) reg [31:0] mem [0:31];
    wire [31:0] asm_n = {d_q, asm};
    always @(posedge clk) begin
        we <= 1'b0;
        if (en_cnt) begin
            asm <= asm_n[31:2];
            ac <= ac + 4'd1;
            if (ac == 4'd15) begin we <= 1'b1; wd <= asm_n; end
        end
        if (we) begin mem[wa] <= wd; wa <= wa + 5'd1; end
        if (rv) ra <= ra + 5'd1;
        if (res_ack) begin wa <= 5'd0; ra <= 5'd0; end
        rq <= mem[ra];
    end
    assign opbuf = rq;

'''
s=s[:i]+new+s[j:]
s=s.replace('genvar i, sg, rr;','genvar i;')
open(R+'sw_unit.v','w',newline='\n').write(s)
print('patched')

# swg_v4_ds2: swg_v4_dsfo + cell stage 2 in DSP48E2 (one lever: the stage-2 subtractions -> DSP lanes)
After v4_dsph moved the column carry into DSPs, the largest per-PE arithmetic left is cell stage 2: four LW-bit
subtractions sharing z'' (v' = z - U, u' = z - V, di = z - ci, dd = z - cd), the open/extend compares (d <= Q), the
x' / y' = Q - d muxes and the hold mux on invalid columns (v, x, fI). Estimated ~25-30 LUT/PE of the ~73 fill LUT/PE.
Change (same pattern as v4_dsph): stage 2 of two rows is ONE 48-bit add bound to a DSP48E2 ALU
(`bind_op op=add impl=dsp latency=0`) whose result IS the cell register state (no logic between the add and the
registers, so the add is not in a combinational path into fabric logic; v3_dsp lost 9 % clock that way).
- Lanes per row [V][U][I][D], LW = nbits(CMAX) (= 4 at 2/-3/-2/-1) value bits + 1 zero guard bit -> 8 (LW + 1) = 40 bits
  for two rows; 128 more DSP per engine at PE 256 (256 total / engine, 4,608 at 18 engines).
- Each lane is X + ~z with ~z = 2^LW - 1 - z'' (stage 1 now registers nz = ~z, free in the z mux LUT), so the lane is
  ~(z'' - X) exactly; consumers absorb the inversion in their LUTs. X = U'' / vL / ci'' / cd''.
- Hold (invalid column) in front of the DSP: V lane X = 0, Y = ~vLm; I lane X = 0, Y = ~dLm (rp2 selects; MUT8 = no hold).
- x / fI and y / fD are no longer registered: the raw di / dd lanes are, and stage 1 derives fL = dL <= Q,
  xL = fL ? Q - dL : 0 (dL = token ? Q + 1 : di; row 0: dU = Q + 1). xLm -> dLm (left di after the token reset).
  MUT18 (ties flipped) moves with the compare (DFlag); MUT1 / MUT8 kept at their decisions.
- The column-carry DSP and DspHs read V = ~nv (inversion folds into the v + oe adder).
csim list = v4_dsfo's (copy).
## Log
- First round (csim 144152 PASS; cosim 144153 / hlsdiag 144154 / OOC 144155 failed at HLS compile): `#define LW
  nbits_u(...)` hit HLS 214-139 (recursive call), the same trap as v4_dsph. Fixed: `static constexpr int LW_C`.
- csim 144156: **CSIM_PASS (46 runs)**, every mutant caught (MUT8 1000, MUT17 332, MUT18 54, MUT20 210, MUT21 88, ...).
  cosim 144157: **COSIM_PASS** (50/50).
- hlsdiag 144158 (PE 64 / NB 1): FillLoop II 1, depth 3, est 196 MHz; FillTask **64 DSP** (32 carry + 32 stage 2),
  LUT est 28.8k (v4_dsph 28.0k: Expression -0.3k, Multiplexer +1.1k), FF 25.8k (25.2k). No saving even in HLS.
- OOC NB1 144159: CU **37,121 LUT** (v4_dsph NB1 32,222, **+15 %**), FillTask 23,127 (18,556), of which FillTask's own
  logic 15,411 (v4_dsph 14,300, **+7.8 %**) and FF 33.7k (31.5k); the rest is the v4_fo per-bank store BRAM wrappers
  (~7.7k here vs ~4.3k in v4_dsph; not part of this lever, the dsfo base has no NB1 run). 256 DSP / engine. WNS +0.072
  -> **396 MHz** (v4_dsph 394), ~11 engines, ~697 GCUPS (NB1 basis). Worst paths: FillTask ap_enable_reg_pp0_iter2 ->
  st_dirm (1 LUT, 92 % route, pipeline-enable fan-out), WalkTask reset -> ap_enable (0 levels), AxiW AwTi +0.285.
- Why it lost: the stage-2 subtractions were only 4-bit (one CARRY8 + 4 LUTs each, sharing LUTs with the hold muxes);
  moving them out leaves the 16 operand-mux bits per PE (hold: V / I lanes X and Y) plus the 40-bit X / Y buses into the
  DSP, and stage 1 now decodes x / y / fI / fD from the 4-bit raw lanes (wider than the 2-bit x / y it read before).
  Fabric 4-bit arithmetic is not worth a DSP lane once the operands need any logic in front.
  Verdict: **NOT KEPT** (CU +15 % LUT, clock flat). Lesson: only arithmetic >= ~8 bits whose operands are plain registers
  (as the 10-11 bit carry) pays off in DSP lanes.

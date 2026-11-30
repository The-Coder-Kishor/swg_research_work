# swg_v4_dsph: swg_v4_ec + column carry in DSP48E2 (one lever: carry arithmetic -> DSP)
Per PE (row m >= 1) the v4_ec carry does two 11-bit adds that share the operand V = vS + oe: hs = ha1 + V (hacc) and
d = e1 - V (relative max). Written as f = ~e, both are "x + V": f1 + V = ~d. Two rows (4 lanes) go in ONE 48-bit add
bound to a DSP48E2 ALU (`bind_op op=add impl=dsp latency=0`), 128 DSP per engine at PE 256 (2,048 for 16 engines).
Lanes (K = nbits(PE * smax - oe) = 10 at PE 256, 2/-3/-2/-1): [H_a K+1][D_a K+2][H_b K+1][D_b K+1], guard bits zero
in both operands so no carry crosses a lane; hacc and the carry are kept mod 2^K (exact: H, cm <= PE * smax < 2^K).
To keep the DSP out of the combinational critical path (v3_dsp lost 9 % clock that way), the add result IS the m2
state (ha2, raw lane ce2): nothing between the add and the registers, so Vivado can pack them as the DSP P register.
What used to follow the compare moves one cycle later:
- take = rvH && r[K] (registered row-valid tv2) and f(m1) = take ? ~0 : r[K-1:0], ci(m1) = take ? m : ci2, at the
  m2 -> m1 shift (a LUT in front of the next DSP's C input);
- the clamp t = max(-Hd - 2oe, 0) reads Hd from ha2[i] (= the old hs[i-1], one cycle later) with the token flag from
  tk2[i-1], and is folded into sp1 = max(sS, t) at the same commit as before (the sT registers are gone);
- the bottom tracker rebuilds cm = (take ? 0 : ~r) + ha2 at row PE - 1.
Mutants: MUT20 (d <= 0: r[K] || r[K-1:0] == ~0), MUT21 (r[K] without tv), MUT17 (sp1 = sS) kept at their decisions.
csim list = v4_nh's (copy).
## Log
- First hlsdiag (143937) / cosim (143935) failed at HLS compile: `#define DK nbits_u(...)` was evaluated as a
  recursive run-time call in range() / bit indices (HLS 214-139). Fixed: `static constexpr int DK_C = nbits_u(...)`.
- csim 143879 (before the fix, g++ only) and 143944 (after): **CSIM_PASS (46 runs)**, mutants caught with the same counts
  as v4_ec (MUT17 332, MUT20 210, MUT21 88). cosim 143943: **COSIM_PASS** (50/50).
- hlsdiag 143942 (PE 64 / NB 1): FillLoop II 1, depth 3, est 196 MHz; FillTask **32 DSP** (= PE / 2), LUT est 25.2k
  (v4_nh 30.3k), FF 28.0k. DspTake stays a 0-latency sub-module (flattened by Vivado).
- OOC NB1: 143948.
- OOC NB1 143948 (run from the agent worktree): CU **32,222 LUT** (v4_ec 37,989, -15 %), FillTask **18,556 LUT** (v4_ec 24,450,
  **-24 %**), 128 DSP / engine, WNS +0.060 -> **394 MHz**; ~13 engines, chip ~256 MHz, **projected 820 GCUPS** (NB1 basis;
  v4_ec 703). Worst paths: fill store BRAM -> words FIFO LUTRAM (the path v4_fo registers), then ap_enable -> sp1.
  Verdict: **KEEP**. Next: NB4 OOC, and v4_dsfo = v4_dsph + the v4_fo store.
- OOC NB4 144018: CU **106,873 LUT = 26.72k/engine**, 512 DSP, **363 MHz**; ~16 engines, chip ~236 MHz, **projected 931 GCUPS**
  -> **new best** (v4_dsfo, same + v4_fo store: 26.85k @ 342 MHz, 876). So the v4_fo store does not help on this base; the
  NB4 clock spread between near-identical designs is ~±5 % (placement). Worst: FillTask add_22ns_22s (a DSP-mapped add,
  DSP_OUTPUT -> j_bj, the bottom tracker) -0.103, WalkTask w_rr -> n0 -0.042. 1 TCUPS at this clock needs 17.2 engines
  = 25.6k LUT/engine (-4 %).

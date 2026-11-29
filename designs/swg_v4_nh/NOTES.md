# SWG v2: SWG-short (local affine, L = 256) rebuilt on the SW-short structure

Started 2026-11-28. Goal: cut the SWG-short engine from ~60k LUT (8 engines, 523.0 GCUPS at 264 MHz) toward the
SW-short engine (~27k est.), to fit 12+ engines. Semantics unchanged: DP-HLS `local_affine` stock (`tools/swg_ref.py`):
no END pointer (a clamped cell reads DIAG), paths run to row 0 / column 0, pointer = dir (2 b) + I-extend + D-extend,
max cell = min row then min column among ties.

## Gate 0: bit-level model (`model_swg2.py`, run locally)
The cell keeps everything relative to Hd = H(i−1, j−1) (a monotone shift, so every compare and tie is unchanged):

| register | meaning | range seen (2/−3/−2/−1) | bits |
|---|---|---|---|
| hin (own) | H(i, j−1) absolute; 0 at the first column | 0..512 | 11 (≤ 5 × 256 scores) |
| V (own) | H(i, j−1) − H(i−1, j−1) | [G0, 5] = [−3, 5] | 4 signed |
| a (own) | H(i, j−1) − I(i, j−1), **saturated at −open + 1** | [0, 3] (raw up to 8) | 2 |
| U (from above) | H(i−1, j) − H(i−1, j−1) | [−3, 5] | 4 signed |
| b (from above) | H(i−1, j) − D(i−1, j), saturated | [0, 3] | 2 |

- **Open vs extend:** `open iff a > −o`, a compare against a constant on 2 bits. Saturating a/b is exact because they only feed
  this compare, plus Iext = V − a + e when it fails (a ≤ −o, so not saturated). NINF boundaries (column −1 for I, row −1 for D)
  are a = b = the saturation value.
- **Clamp:** H < 0 ⇔ hin < V − mx, with V − mx ≤ −G0 (mx ≥ Iopen = V + G0). So only hin < −G0 (≤ 3 here) can
  clamp, and the test uses the low 2–3 bits of hin. On clamp Hr = −Hd and the pointer is DIAG.
- **Outputs:** V' = Hr − U, U' = Hr − V, a' = Hr − I, b' = Hr − D (then saturated), H(i, j) = hin + U'.
- **Max cell:** SW-short's column carry plus a bottom tracker, unchanged.
- The model asserts H equals the textbook max(0, …) at every cell and compares (score, tb_i, tb_j, path) with
  swg_ref. Results are in `gate0_model.log`: scorings 2/−3/−2/−1, 2/−3/−2/−2, 1/−1/−1/−1, 2/−4/−4/−2, 3/−3/−3/−1 ×
  kinds sw / adv (tie- and clamp-heavy) / affedge × seeds 1–3 × 200 pairs.
- Pointer: all 12 (dir, iext, dext) combinations occur, so it stays 4 bits.

## What goes away vs today's SWG-short (`notes/swg_short/fill_swg_cs2_gn.cpp`), per PE
| today | v2 |
|---|---|
| tracker rings + shadows (best, col) ×2 streams ≈ 76 FF, 256:1 scanner | column carry 11 + 8 = 19 FF, no scanner |
| per-PE scoring shift chain `kp` (7 fields) ≈ 43 FF | constants broadcast per bank of 32 PEs (or fixed scoring) |
| column index chain (8 b ×2) | none (the bottom counts columns) |
| H, Hm, Hp, D0 precompute sS / sT / sp1 ≈ 51 FF | hin 11 FF |
| diff state 5–7 bit fields + mid-pipeline copies ≈ 57 FF | V 4, a 2, U 4, b 2 = 12 FF |
| C-slow: everything ×2, delay line 4 b × 62 = 256 bits | no C-slow: 4 b × 31 = 124 bits |
| **≈ 267 FF + 256 delay bits** | **≈ 57 FF + 124 delay bits** |

## Resource and throughput estimate (to replace with an OOC run)
Cell LUT ≈ 100 per PE (4-bit add/compare network ~60, hin adder 11, carry compare + mux ~27, clamp/pointer ~10). Engine
≈ 256 × 100 + 2 walkers (~6k) + control ≈ 35k LUT, against ~60k today and ~27k est. for SW.

| engines | LUT (est.) | GCUPS @ 220 / 250 / 264 MHz (× 0.963 efficiency) |
|---|---|---|
| 8 (today: 523.0) | — | — |
| 12 | ~420k | 651 / 740 / 781 |
| 13 | ~455k | 705 / 801 / 846 |

**Clock is the main risk.** The plain (non-C-slow) SWG cell reached only 308 MHz OOC (≈ 194–237 MHz on the chip). That is
why C-slow was added. v2's cell is narrower (4-bit values, constant compare for open/extend, no D0 chain; the old
worst path was zr/H → D0 → yU → fD), but whether it holds ≥ 250 MHz without C-slow needs the one-CU OOC. If it
doesn't, C-slow can come back on the smaller state (+~70 FF per PE instead of +~130).

**Beyond ~0.85 TCUPS** SWG needs the levers this rebuild doesn't use: a score-only fill with a banded traceback engine
(no pointers or delay line in the main array), adds in DSP blocks, or 2-row PEs.

## Gate 0 result (local, 2026-11-28)
`gate0_model.log`: **9,000 pairs, 0 mismatches**: 5 scorings × kinds sw / adv / affedge × seeds 1–3 × 200 pairs.
Ranges seen set the widths: V/U span [G0, max(s) − G0] (5 bits signed covers every admitted scoring, e.g. [−6, 8] at
2/−4/−4/−2); a/b ≤ −open + 1 (3 bits); clamp threshold ≤ −G0 (≤ 6 seen; the test uses hin < 16); H ≤ 768 seen (11 bits).

## HLS tree (`dphls_swg_v2/`, written 2026-11-28, not compiled yet)
Copy of `dphls_swg_short3cs_a`. Only the fill is new (`src/short_top.cpp`, `CellV2` + `FillIter`); the walker, Gather,
AxiW, loaders (+ the Lq stream), store (2 sets × 4 slots), host and output format are unchanged.
`include/swgshort.h` holds the v2 admission rule. Fill mutants: 1 boundary reset, 4 credit, 8 bubble hold, 9 slot,
12 drop flag, 17 no clamp, 18 no a/b saturation, 19 bottom tie rule, 20 non-strict carry, 21 rows ≥ Lq unmasked;
walker mutants 5, 6, 7, 10, 13 as in swg_short3. Gate 1, chip and card: `notes/RUN_SW_SWG.md`.

## Next
1. HLS fork from `dphls_sw_short` (the walker and Gather from `dphls_swg_short3cs_a`: 4-bit pointer, stock state
   machine, paths to the boundary). csim vs swg_ref with the existing SWG-short csim lists.
2. One NB2 or NB4 CU OOC at VCLK 2.6, plain and C-slow → LUT per engine, Fmax → engine count.

---
# swg_v3_flat: iteration log (AGENT_LOOP.md)

## Baseline: swg_v2 (`tcups`), 2026-11-28
- csim: CSIM_PASS (45 runs; mutants now really run, see slurm/csim.sh fix). cosim (PE 64 / SL 128, 50 pairs): PASS, 50/50 exact.
- csynth (PE 256, NB 4): FillLoop II = 1 but **depth 257**; est. Fmax 137 MHz; FillTask est. 224k LUT / 277k FF per engine.
- Cause (verbose schedule, `slurm/hlsdiag.sh` at PE 64: depth 65): HLS put PE k's cell in stage k + 2. The neighbour handoff
  `st.ub[i+1]` / `st.bb_[i+1]` is a loop-carried RAW through partitioned "memory", and the scheduler placed each PE's load
  at or after the stage of the store above it, so the array became a 256-stage systolic skew. Correct (csim/cosim pass),
  but every per-PE input (lref, tk, rp, q, k constants) got delay registers down the staircase: ~1,080 FF per PE.

## Iteration 1: FillLoop latency bound
- Hypothesis: bounding the iteration latency keeps the whole array in one stage; the staircase registers disappear.
- Change: `#pragma HLS latency max = 2` on FillLoop (SWGV3_FILL_LAT; 2 for the walker-read BRAM). No C change.
- HLS at PE 64 / NB 1 (FillTask): depth 65 -> **2**; register FF 57,550 -> **11,876** (-79%); register LUT 17,696 -> **0**;
  total LUT est. 58.1k -> **38.4k** (-34%). Est. Fmax unchanged 137 MHz (cell recurrence ~7.3 ns in HLS's model).
- csim: CSIM_PASS (45 runs). cosim: COSIM_PASS (50/50).
- csynth (PE 256, NB 4): FillLoop II 1, depth 2; est. Fmax 137 MHz; FillTask est. 145.6k LUT / 45.1k FF per engine
  (v2: 223.9k / 277.2k). CU est. 642k LUT / 223k FF (v2: 956k / 1,151k).

## Iteration 2 (swg_v3_cell): ADiffPES cell, clamp folded into s'
- Hypothesis: v2's cell loop is 22 logic levels (OOC 149 MHz: vin -> iob mux -> Iv -> max -> max -> clamp(hin) -> Hr ->
  a' = Hr - Iv -> saturate -> A) because every step is sequential. The proven swg_short3cs_a cell (308 MHz plain, 10 levels)
  stores I / D *offsets* (x = I - H_left, y = D - H_up, flags fI / fD), so the loop is 2 parallel adds -> 3 parallel
  compares -> select -> subtract; and the clamp is folded into s' = max(s, -Hd) one column ahead, taking hin out of the loop.
- Change: CellV3 (x / y 5 b, ci / cd / s' / z 6 b, z - ci 7 b); s' precomputed for PE i >= 1 from the PE above's
  pre-update hh (Hd = H(i-1, j-1), saturated at 31: exact because s >= 2 (open + extend) - 1 >= -31 under the admission),
  token / row 0 -> max(s, 0). State per PE: V, X, fI, hh, sp (+ yb, fdb, ub to the PE below); a / b saturation gone.
- MUT18 ("no a/b saturation") has no counterpart in this cell; re-seeded at the same decision as "open/extend tie
  flipped" (extend iff z - ci < -open instead of <=). Caught: 34 mismatches (adv, 1000 pairs). MUT17 (no clamp): 997.
- csim: CSIM_PASS (45 runs, every mutant caught).
- HLS at PE 64 / NB 1 (FillTask): depth 3; est. Fmax 137 -> **182 MHz**; expression LUT 31.9k -> 26.7k (-16%),
  mux 6.5k -> 6.2k, register FF 11.9k -> 13.0k (+10%: s' and flags).
- cosim / csynth / OOC: submitted (143581-143583).

### Iteration 3: swg_v3_cs = v3_cell + 2-way C-slow fill (2026-11-29)
- Hypothesis: the v3_cell own-state loop (add -> compare -> select -> subtract -> compare -> select) is still one cell
  per cycle (HLS est 182 MHz, far below ~380). Splitting it over 2 cycles with 2 interleaved pair streams (the
  swg_short3cs_a scheme, which took the plain cell from 308 to 377 MHz OOC at ~ -4 % LUT) should roughly double Fmax
  for little LUT (registers double; the store/deskew lines double in depth, SRL).
- Change (one lever: C-slow): fill section rewritten. Stage 1 = ci / cd / compares / z select; stage 2 = v' / u' / di /
  dd / fI / fD / x' / y' / H. Two streams = sets 0 / 1 (pair parity), per-stream control ring (FCs). Kept from v3:
  ADiffPES cell, column-carry max cell (now 2 carry registers per PE, compare at m1 -> m2) + per-stream bottom
  tracker (in the ring); row-valid bit travels with the query base (3-bit staging) and then with s' -> stage 1 -> H.
  Job slot = per-stream job counter (the same stream's next eop can enter before the job leaves).
  All fill mutants re-implemented at their new sites (1, 4, 8, 9, 12, 17-21).
- csim: CSIM_PASS (45 runs; every mutant mismatches; no STORE_LATE / overrun in base runs). cosim / csynth / OOC / hlsdiag: 143664-143667.
- HLS at PE 64 / NB 1 (FillTask): depth 3, est. Fmax 182 -> 196 MHz (swg_short3cs_a's own est. was 197 -> 377 OOC); LUT est 33.0k -> 35.0k (+6 %: mux 6.2k -> 8.7k), FF 13.0k -> 28.6k.
- csynth (PE 256, NB 4): FillTask est 130.6k LUT (+5 % vs v3_cell 124.2k) / 108.6k FF (2.2x), est 196 MHz, II 1.
- OOC (NB 4, VCLK 2.6): CU 204,281 LUT -> **51.1k LUT/engine** (v3_cell 53.9k, -5 %); WNS -0.210 -> **Fmax 356 MHz**
  (v3_cell 305). Per task (routed): FillTask ~43.2k LUT / 48.9k FF / 64 B36 each (~168 LUT/PE, 85 % of the engine),
  WalkTask 1.4k each (x2), CU shared (AXI/loaders/Gather) ~13k per CU. Worst paths now flat: FillTask query-staging
  control p_vld -> st_qb (8 levels) -0.210, WalkTask -0.116, AxiW -0.063, Gather -0.032, LoaderR -0.001.
  Projected ~8 engines x chip 231 MHz = **456 GCUPS** (+17 %). Verdict: **KEEP**. Routed DCP kept (out/ooc/.../routed.dcp).

---
# swg_v4_fix: v3_cs + compile-time scoring (PLAN_1TCUPS levers 2 and 3), written 2026-11-29 off-cluster
- Change: with `-DSWG_FIXED_SC -DSWG_FM/FX/FO/FE` (host sign convention: open/extend negative), FillIter builds `k`
  from constants instead of reading the per-call `st.k`, so the per-PE compares / adds against k.q, k.e, k.oe, k.sm,
  k.sx fold. The penalties port and LoaderR are untouched (the value is ignored by the fill). Without the flag the
  tree is identical to v3_cs.
- Expectation: NW `chase3_const` saw -11.7 % CU LUT and +19 % clock. The affine cell has more constant operands, so
  fill LUT/PE 168 -> ~140 is the target.
- csim list `csim/list_swg_v4_fix.txt`: every v3_cs run compiled at its own scoring, plus `v4_mutsc` (built for
  2/-3/-2/-1, checked against 2/-3/-2/-2) that must FAIL. That proves the constants are really used.
- Presets: `v4_fix` (NB4 x NK4) and `v4_nb8` (NB8 x NK2, CU glue over 8 engines). Run OOC on both before building.
- Not compiled here (no toolchain on the laptop): expect csim to be the first real check.

## Bring-up on the cluster (2026-11-29)
- Script fix: slurm/hlsdiag.sh did not pass ${EXTRA_DEFS} (FIXED_SC) to the HLS compile, so a diag of v4_fix would
  have run with run-time scoring. Added, as in cosim.sh. (csim uses the per-line -D flags of the list; OOC/csynth/build
  use $DEFS, which already includes EXTRA_DEFS.)
- Compile: no errors (no source fixes needed).
- csim (143730): **CSIM_PASS, 46 runs**: every base run exact at its compiled scoring, every mutant caught;
  v4_mutsc (built 2/-3/-2/-1, checked against 2/-3/-2/-2) fails with 346 mismatches, so the constants are used.
- Submitted: cosim 143734, OOC v4_fix (NB4) 143735, OOC v4_nb8 (NB8) 143736, hlsdiag 143737.

---
# swg_v4_narrow: v4_fix + compile-time field widths (PLAN_1TCUPS lever 1), 2026-11-29
- Hypothesis: with fixed scoring every cell field has a known range, but v4_fix still stores them at the run-time
  widths (V/U/x/y 5 b, ci/cd/z/s' 6 b, di/dd 7 b). Storing each as an unsigned offset from its minimum (oe = open +
  extend) makes the offsets cancel in every compare / difference and shrinks the adders, compares, selects and
  registers: at 2/-3/-2/-1, x/y 5 -> 2 b, V/U 5 -> 4 b, ci/cd/z/s'/di/dd 6-7 -> 4 b. Expect -15-25 % fill LUT.
- Change (fill only): vS = V - oe, uS = U - oe in [0, smax - 2 oe]; tx = x - oe, ty = y - oe in [0, -open];
  ci'' = vS + tx, cd'' = uS + ty, z'' = select, s'' = max(s' - 2 oe, 0) (s'' < 0 never wins, as ci'', cd'' >= 0);
  v' = z'' - uS, u' = z'' - vS, di = z'' - ci'', x' = fI ? -open - di : 0; H = (H_left - vS) + z'' + oe.
  Clamp precompute: only Hd < -2 oe can clamp (t = -Hd - 2 oe, else 0). Boundaries: token vS = -oe, tx = 0; row 0
  uS = -oe, ty = 0. FIXED_SC required (#error otherwise). csim-only SWG_RANGE asserts abort on any out-of-range
  v'/u'/z'' on a valid cell (a wrong bound fails loudly). Mutant sites kept (MUT1/8/17/18 at the same decisions).
- csim: submitted 143738.
- csim (143738): **CSIM_PASS, 46 runs**; SWG_RANGE fired only in the MUT1 run (garbage state, expected), never in a base run.

---
# swg_v4_nh: v4_narrow + v3_hacc (2026-11-29)
- Why now: the v4_narrow HLS bind report shows the 11-bit absolute-H datapath is ~1/4 of the fill's operator LUT
  (H update 30, Hm subtract + compare 36, H_left token mux 11, carry 11 LUT/PE est.) while the cell is 2-4 b wide.
  v3_hacc (branch worktree-agent-a98013789e71252bb, csim/cosim pass, HLS -6.3 % on v3_cs, OOC 143701 pending)
  removes exactly that: H(m, j) = H(m-1, j) + V(m, j) is accumulated in the column carry (ha1/ha2), and the clamp's
  Hd = H(i-1, j-1) is read from it (hs[i-1]) in the same cycle. Ported by hand onto the narrow cell: V = vS + oe.
- OOC is submitted only after the v3_hacc OOC confirms its saving (PLAN lever 0 rule).
- csim (143747): **CSIM_PASS, 46 runs** (SWG_RANGE only in MUT1). hlsdiag PE 64 (143748): FillTask LUT 32.5k -> **30.3k (-6.7 % vs v4_narrow; -13.4 % vs v3_cs 35.0k)** (expression 23.3k, mux 6.9k), FF 26.0k, est 196 MHz.
- cosim (143749): **COSIM_PASS** (50/50). OOC (NB4) 143750 running.
- v3_hacc OOC confirmed the hacc saving after routing: FillTask 40.1k vs 44.0k LUT (-8.8 %), 368 MHz. Port kept.
- OOC NB4 (143750): CU 132.4k, 33.1k LUT/engine, 358 MHz, ~13 engines, ~746 GCUPS. FillTask 25.0-25.5k routed, WalkTask 1.4k x2, AxiW 1.8k, Gather 1.6k, LoaderR 1.1k. Worst path -0.19 ns: fill BRAM -> words FIFO (LUTRAM). Kept.
- OOC NB8 (NB_OVERRIDE=8 NK_OVERRIDE=2) submitted as 143813 to measure glue amortisation on v4_nh directly.

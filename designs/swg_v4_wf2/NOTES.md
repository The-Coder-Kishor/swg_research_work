swg_v4_wf2: v4_rl with a two-column-per-turn fill (FAST_WF2 idea, user request 2026-12-07)
- Question (user): "if swg_v4_rl does FAST_WF2 will it be faster?" FAST_WF2 (align.cpp, global-linear kernel) makes
  each PE compute two cells of its row per iteration. rl does one cell per PE per clock (C-slow 2: half a cell per stage).
- Change (one lever): stage 1 / stage 2 of the C-slow become a whole cell each. A stream turn carries a column pair
  (A = 2k, B = 2k+1); PE i's stage X computes cell (i, A) of stream ph, stage Y cell (i, B) of stream 1 - ph with A's
  registered result as its left input. Per stream the loop is still X -> Y -> X (2 cycles), so C-slow stays; per PE
  2 cells / clock. Everything else follows:
  - column chain carries two bases and two valid bits; token on A (column 0), eop on B (column SL - 1);
  - up inputs wait one extra cycle (xud / yud), the DSP column carry reads A one cycle late (vad);
  - column carry: one DSP per row, lanes A / B (rl: rows 2p+1 / 2p+2 in one DSP) -> 255 DSP / engine (rl 128);
  - clamp of B: Hd_B = H(i-1, A) = Hd_A + U_A(i-1), added a cycle ahead (hdB);
  - bottom tracker: lane A then lane B per pair (min row, then min column);
  - deskew carries 6 b per cycle; store words hold both columns (192 b x half depth: same RAMB36 count);
    the walker read selects the half (c % 2); walker / Gather / AxiW unchanged;
  - query staging shifts 2 bases per turn (a pair takes SL / 2 turns).
- Expectations before measuring: the per-cycle path is a whole cell, which is the non-C-slow cell (v3_cell OOC 305 vs
  v3_cs 356 MHz, -14 %), so the chip clock should land ~250 MHz instead of 293.5; per engine 2 x 250 / 293.5 = 1.7x
  throughput for roughly +60-80 % LUT. The card is power-bound (16 rl engines at 293 MHz = 65.1 W sustained, M9), so
  wf2 only beats rl on the card if it needs less energy per cell (fewer registers per cell: no C-slow mid registers,
  shared column chain / staging / control); it cannot simply run more cells per second at the same energy.
- Also watch: walker throughput (pairs now finish every SL / 2 turns per stream; each walker step is one cell).

## csim 146339 / 146344
- 146339: CSIM_FAIL, max cell (i, j) wrong in most pairs while the traceback from the wrong cell joined the oracle path.
  Debug csim (out/wf2dbg: 4 pairs, tracker + per-cell V dumps vs a Python DP, csim-only WF2_DBG prints):
  1. B clamp: Hd_B = D0 + U_A(i - 1) was computed inside the commit loop after row i - 1 had overwritten xu[i - 1]
     (this cycle's other-stream value). Moved to its own pass before the commit.
  2. Query switch: rl latches the staged query into a per-PE q_next at the token, and the token reaches PE i i turns
     later. A pair used to last SL = SPE turns; now SL / 2, so the stream's next token overwrote q_next while the
     previous token was still in rows >= 128 (first wrong cells: column 0, row 131). Fix: q_next per pair parity
     (qn / qm rings), the parity bit travels with the token. +2 x 3 b registers per PE.
- 146344: **CSIM_PASS (46 runs, every mutant caught)**. Cosim 146346 **COSIM_PASS** (pe64 mix n50, 0 mismatches).

## OOC 146345 (NB4 CU)
- Fmax **322 MHz** (rl 358, -10 %; the expected -14 % of a whole-cell path came in a bit better).
- FillTask per engine: 37.1k LUT, 51.8k FF, 255 DSP (rl 17.3k / 30.9k / 128). Per cell computed per clock (wf2 512,
  rl 256): LUT 72 vs 68 (+7 %), FF 101 vs 121 (-16 %; the C-slow mid registers are gone). CU 172k LUT, so 16 engines
  would take ~690k LUT (~79 % of the U50) - not buildable at a useful clock.
- Projection: per engine 2 x 322 / 358 = 1.8x rl at the same utilisation. But the card is power-bound (rl at 293 MHz is
  65.1 W sustained). At equal energy per cell wf2 also lands at ~1.16 TCUPS; any gain must come from the lower FF
  count per cell (maybe 5-10 % less dynamic power per cell). Only a card power measurement settles it.
- Chip build 146517: preset v4_wf2_12 (2 engines x 6 CUs, 3 per SLR, 18 HBM banks, 24 switch ports). 12 x 512 =
  6,144 cells per clock (rl 4,096), so ~195 MHz gives rl's 1.16 TCUPS; the card run ramps the clock under the guard.

## Chip builds
- 146517 (v4_wf2_12, 12 engines): **failed at route**, 981,022 node overlaps after 9.6 h; Vivado warned the LUTs may
  not suffice. Not marginal: 12 wf2 engines (~520k LUT incl. glue, 255 DSP columns each) do not route on the U50.
- 146865 (v4_wf2_10, 10 engines = 5,120 cells / clock): last size worth trying. Needs >= ~235 MHz on the chip to match
  rl's 1,162.9 GCUPS (rl's mixed 20-engine build of similar LUT total closed at only 221 MHz, M7), so the expected
  answer is "not faster"; the build settles it.
- 146865 (v4_wf2_10): **failed at route** too ("global congestion level 7"). Closed: wf2 is ~1.8x rl per engine but
  needs ~2x the logic and denser wiring (two cells per PE, one DSP per row); on the U50 no buildable wf2 size beats
  16 rl engines, and the card is power-bound anyway.

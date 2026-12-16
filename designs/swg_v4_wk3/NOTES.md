swg_v4_wk3: v4_wk2 + bank-selective walker reads (2026-12-16, user: cut the core current so G3 at 330 MHz runs)
- Why: G3 (wk2, 330 MHz) is exact but crashes the card above ~45 A VCCINT (draws 49.5 A); it needs ~5-6 A less
  (designs/swg_v4_wk2/NOTES.md, RUNS.md "G3 crash analysis").
- Finding: the walker read path read all SNBK = 8 banks of a set (8 x 3 RAMB36) on every request and kept one
  (SWG_WR = SG = 32: p.w = bk[h]). Walker reads run at a rate comparable to the fill's writes.
- Change (one lever): read only bank hb (= h, or h >> 1 when SWG_WR < SG); the other banks' read enables stay low.
  The packet word is unchanged, so outputs are identical.
- Expected: BRAM is ~9 % of core dynamic power (rl_impx vectorless report: 2.8 of ~30 W), so up to ~1 W / ~1.2 A.
  Not enough alone for G3; one step of several.

## Result (2026-12-16)
- csim 148586 PASS. OOC 148587: 378 MHz, CU LUT 103,852 (+11k vs wk2: the 8-way bank-select mux).
- Vectorless power (tr 12.5 %), wk3 vs wk2 per CU: dynamic 7.218 vs 7.284 W (-0.9 %).
  BRAM -0.044, signals -0.085, LUT logic +0.066, clocks +0.024.
- Verdict: rejected. About -0.3 A over 4 CUs vs 5-6 A needed. BRAM read enables were never the big cost.
  The PE arrays (signals, LUT, clocks, DSP) are.

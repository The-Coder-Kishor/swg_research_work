# Plan: 1.5 TCUPS on the U50 (2026-12-06)

Best today: v4_rl, 16 engines x 256 PEs at 293.5 MHz, **1,162.9 GCUPS EXACT** (96.7 % PE utilisation), card peak
55.7 W. Target: 1,500 GCUPS (+29 %).

## The two budgets
- **Throughput:** 1,500 / (256 x 0.967) = 6,060 engine-MHz. Options: 16 engines at 379 MHz, 20 at 303, 24 at 253.
  The chip has never exceeded ~300 MHz with 16 engines (OOC per CU ~358), so this means **more engines**.
- **Power (the binding one):** the U50 slot gives ~66 W (5.5 A on 12 V); guard at 66 W / 5.2 A.
  Measured: ~25-28 W idle (incl. ~9 W HBM subsystem, Vivado estimate) + ~26 pJ per cell above idle
  (55.7 W peak at 1,163 GCUPS, card at 45 C). At 1,500 GCUPS: 25 + 39 = ~64 W before the leakage rise of a hotter
  die. **1.5 TCUPS needs ~15 % less energy per cell or a lower idle floor**, as well as more engines.
- **Area:** 20 engines with the URAM store sat 11 h in placement (v4_un20); 2 x 10 CUs cannot be routed through the
  HBM switch (v4_rm20); NB=5 is not allowed (FAST_TBOUT=3). With ~23k LUT per engine, 16-18 engines is the practical
  limit, so more engines also needs **smaller engines**.

## What the literature uses, and where we stand
| Technique (source) | Status here |
|---|---|
| Linear systolic array, one PE per query base, anti-diagonal wavefront (FPGASW, PLOS ONE 2021, DP-HLS) | done (256 PEs/engine) |
| Narrow difference cells instead of absolute scores (Suzuki-Kasahara difference recurrences) | done: 5-bit V/U, 3-bit a/b, 11-bit H |
| Compact pointers | done: 3-bit relocated pointers (v4_rl) |
| Score-only fill + separate traceback of a narrow band, verified, rare fallback (SeedEx MICRO'20 speculate-and-test; Darwin/GACT tiles) | **not done**: biggest structural lever |
| Fewer, wider memory ports per CU | done for rm (3 ports/CU) |
| Published FPGA SWG with traceback: 32.6 GCUPS (DP-HLS), 128 GCUPS (PLOS ONE), ~1.7 TCUPS only for gapless filters on a U50 | we are already far above published SWG-with-traceback numbers |

## Ranked steps
1. **Measure where the joules go** (Vivado hierarchical power, job 146285; card idle vs HBM clock). Cheap, decides 3-5.
2. **Lower the idle floor:** hbm_aclk 450 -> 300 / 200 MHz (timing-safe xclbin edit; our HBM traffic is a few
   hundred bytes per 65k-cell alignment). Card test running. Every watt saved is ~38 GCUPS of headroom.
3. **power_opt_design** (Vivado clock-enable / BRAM-enable gating; same netlist, job 146286). Typical 5-15 % on
   BRAM-heavy designs; card sweep at 250 MHz vs rl's 60.5 W.
4. **Score-only fill + banded traceback (SeedEx-style):** the fill drops pointer generation, the deskew SRLs
   (~1.4k LUT/engine), the 48 RAMB36 store and its write power; it reports max score and end cell. A small banded
   traceback engine recomputes a band (e.g. 32 wide, ~12 % extra cells) around the diagonal of the end cell and
   checks the banded score equals the full score; mismatches go to a full-store engine or the host. Smaller, cooler
   engines are what allow 20-24 engines under 66 W. Multi-week redesign; exactness stays checked by csim/mutants.
5. Then 20-24 engines with whichever of 2-4 paid off.

Target arithmetic: 22 engines at 280 MHz = 1,525 GCUPS; at ~20 pJ/cell + 21 W idle that is ~52 W.

## Results
- Step 2 (HBM clock, card, M2): hbm_aclk 450 -> 300 -> 200 saved only 0.4-0.8 W idle / 0.5-0.7 W load, and cost
  2.5 % kernel throughput (the loaders wait on HBM). The ~9 W "HBM subsystem" in the Vivado estimate is mostly not
  clock-dependent switching. Dropped; the idle floor has to come from elsewhere (or not at all).
- Step 4 model (tools/band_tb_model.py, 2026-12-06): the traceback is not the local path; it runs from the max cell
  to row 0 / column 0, and EXACT compares the path incl. ties. Exactness by construction: the band engine computes
  lower and upper bounds of H / I / D (unknown outside cells get provable bounds), and a pair is accepted only if
  every traceback decision is the same for all values in [L, U]; otherwise fallback. Smoke test (60 mix pairs):
  bounds from S* only certify 18-62 %; with the fill's column maxima as the outside bound (already computed by the
  column-carry max) **W=32: 98.3 %, W=64: 100 %**, every certified path equal to the oracle. Cost: the band engine
  runs 2 recurrences over 23 % (W=32) of the cells, so the redesign only saves energy if pointers + store + deskew
  are more than ~35-40 % of today's per-cell energy -> power breakdown M1b decides. Full run M4.
- **Step 4 verdict: not worth building (2026-12-06).** Full model run (M4): certified W=32 / W=48 = mix 98.3 / 99.7 %,
  adv 91.9 / 97.0 %, affedge 95.0 / 95.7 %, but the headline tput set (random pairs) only **52.6 / 88.6 %**. Its max
  cell lies anywhere and the zero region is full of small random hits, so the column-max bounds are loose. At
  W=48 the band engine does 2 recurrences over ~21 % of the cells (~0.4 fill-equivalents) and 11 % of the pairs
  still need a full-pointer engine. Power breakdown (M1b, vectorless): the pointer store + deskew + pointer logic
  are ~18 % of the fill's 20.7 W; break-even needs ~35-40 %. Net: more energy per pair, not less.
- Where the fill's energy actually goes (chip-wide, 300 MHz): signals 10.1 W, LUT logic 5.8, clocks 5.6,
  **DSP 3.0 W (the column-carry max tracker, 128 DSP48 per engine)**, BRAM 2.8. Next levers: a cheaper max
  tracker (~14 % of the fill), power_opt (M3), and the C-slow register load (clocks + signals).

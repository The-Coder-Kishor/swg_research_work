swg_v4_r2: v4_wk2 with 2 rows per PE (option 3 of the 2026-12-16 core-current levers, PLAN_2TCUPS A5)
- Idea: 128 physical PEs per engine, each computing rows 2p and 2p+1 of the same column in one stream turn (vertical
  dependency chained inside the PE, 2-way C-slow kept). Shares the reference/column chain, valid/token/eop bits,
  control and pipeline registers between 2 cells. Expected -10 to -20 % energy per cell at some clock loss.
- Structure: to finish both rows of a column in one stream turn (2 cycles), row 2p+1's stage 1 must run in the same
  cycle as row 2p's stage 2, chained (otherwise it is just two PEs, skewed by a turn). The per-cycle path is then a
  whole cell, the same as swg_v4_wf2 (2 columns per PE, horizontal chain inside the PE): r2 is wf2 transposed, with
  the same cell logic per 2 cells. wf2 shares the query staging, r2 shares the column chain; both are small next to
  the cell. So wf2's measured energy per cell is the gate for r2.

## Gate (2026-12-16): vectorless power of the wf2 OOC vs wk2 / rl
- Jobs 148683-148685 failed in 7 s (TCL=tcl/power_report.tcl relative: vivado_tcl.sh cds to scratch first; give an
  absolute path). Resubmitted with $PWD/tcl/power_report.tcl: wf2 148686, rl 148687.
- Same settings for all: routed OOC DCP (NB4 CU), ap_clk 2.600 ns, default toggle 12.5 %, depth 7.
  Reports: out/power/{wk2,rl,wf2}_ooc_tr12/power.rpt. Cells per clock per CU: wk2 / rl 4 x 256 = 1,024, wf2 4 x 512
  = 2,048.

| per cell-per-clock (mW)     | rl     | wk2    | wf2    | wf2 / rl |
|-----------------------------|--------|--------|--------|----------|
| CU dynamic                  | 7.157  | 7.113  | 7.678  | **1.073** (vs wk2 1.079) |
| FillTask (sum of 4)         | 6.420  | 6.360  | 7.322  | **1.141** |
| Clocks                      | 1.450  |        | 1.084  | 0.75     |
| LUT as logic                | 1.563  |        | 2.245  | 1.44     |
| Registers                   | 0.171  |        | 0.139  | 0.81     |
| SRL                         | 0.126  |        | 0.099  | 0.79     |
| Signals (routing)           | 2.200  |        | 2.516  | 1.14     |
| BRAM                        | 0.708  |        | 0.636  | 0.90     |
| DSP                         | 0.925  |        | 0.937  | 1.01     |
| VCCINT dynamic (mA)         | 8.359  | 8.307  | 8.979  | 1.074 (vs wk2 1.081) |

- Reading: the register / clock-tree saving is real (-25 % clocks, -19 % FF per cell: the C-slow mid registers per
  cell go away), but it is outweighed by the logic: the whole-cell path is deeper, so LUT power per cell rises 44 %
  (more LUTs per cell, +7 %, and higher propagated toggle through two chained halves) and routing +14 %. Net
  **+7 % CU / +14 % fill energy per cell**. Vectorless numbers; the chained-cell glitching is if anything
  under-estimated by a vectorless run, so the real sign is unlikely to flip.
- GCUPS math (energy ratio 1.07 vs wk2; OOC Fmax estimate 388 x 322 / 358 = 349 MHz, chip ~0.8 x = 279 MHz):
  clock-limited 4,096 x 279 x 0.979 = 1,120 GCUPS; current-limited (44.4 - 10.3) / (0.0276 x 1.07) = 1,155
  (wk2 at ratio 1: 1,236). Sustained = min = **~1,120 GCUPS < 1,202.8** (best). Even at ratio 1.0 the clock loss
  alone (1,120) loses.
- Area / routing: wf2's 2-cells-per-PE fill did not route at 12 or 10 engines on the U50. r2 at equal throughput per
  engine (256 cells / clock in 128 PEs) would be ~wf2's per-cell area (+7 % LUT per cell vs rl) with the same
  denser whole-cell wiring; 16 engines would be ~wk2's LUT x 1.07, plausibly placeable but at the lower clock above.

## Decision
- Gate failed (2 cells per PE costs +7 % energy per cell, not the >= 5 % saving needed). **Not implemented**; no
  csim / OOC run. designs/swg_v4_r2/ is an untouched copy of swg_v4_wk2 apart from this file.

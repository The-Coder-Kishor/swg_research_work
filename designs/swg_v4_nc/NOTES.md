swg_v4_nc: v4_wk2 without the 2-way C-slow (option 4 of the 2026-12-16 core-current levers; PLAN_1p5T.md item 4)
Status: **stopped at the gate (2026-12-16). Not implemented**: the source tree is still an untouched copy of wk2.

## Gate: energy per cell, plain cell vs C-slow (vectorless, 12.5 % toggle, depth 7)
The old v3 OOC dirs had no routed.dcp because DCP saving was added later. Re-ran OOC with OOC_TAG=pw: v3_cell 148689,
v3_cs 148690. Fmax and LUT came out identical to the originals. Power: 148695 -> out/power/v3_cell_ooc_tr12,
148696 -> out/power/v3_cs_ooc_tr12. Both DCPs are constrained at 2.6 ns (385 MHz). Both designs do 4 engines x 256 PEs
= 1,024 cells per clock.

| | v3_cell (plain) | v3_cs (C-slow) | plain / C-slow |
|---|---|---|---|
| OOC Fmax | 305 MHz | 356 MHz | 0.857 |
| CU LUT / FF | 215.5k / 115.1k | 204.3k / 221.6k | LUT +5.5 %, FF -48 % |
| Dynamic, CU | 11.360 W | 11.810 W | 0.962 |
| FillTask x4 | 10.628 W | 11.072 W | **0.960** |
| Clocks | 1.083 | 2.142 | -1.06 W |
| Register | 0.092 | 0.340 | -0.25 W |
| LUT as logic | 5.317 | 4.506 | **+0.81 W** |
| Signals | 3.816 | 3.652 | +0.16 W |
| Vccint dynamic | 13.32 A | 13.82 A | 0.964 |
| Fill pJ/cell at 385 MHz | 27.0 | 28.1 | |

Removing the C-slow saves the clock-tree and register power, as expected. But the single-cycle cell is a deeper and
slightly larger LUT network, and its logic and signals take back about 0.97 W of the ~1.3 W saved. Net: **-4 % energy
per cell, not the -15 to -25 % that PLAN_1p5T estimated**. For comparison, wk2 (out/power/wk2_ooc_tr12): fill
6.48 W / 4 engines = 16.5 pJ/cell, dynamic 7.284 W = 18.5 pJ/cell.

## GCUPS math (limit 44.4 A; I = 10.3 A + 0.0276 A/GCUPS x r; r = 0.962 from the gate)
- Power alone would allow (44.4 - 10.3) / (0.0276 x 0.962) = **1,284 GCUPS** (wk2: 1,235).
- Throughput: GCUPS = engines x 256 x chip MHz x 0.979. To beat 1,202.8 the design needs more than 4,799 engine-MHz:
  16 engines at > 300 MHz, 20 at > 240, or 24 at > 200.
- 16 engines (4 x NB4). wk2's chip clock is 300 MHz plain and 330 with impx/fanout_rl. Scaling by the
  plain/C-slow Fmax ratio of 0.857 gives ~257 / ~283 MHz -> **1,031 / 1,135 GCUPS**.
  - Best case, assuming no clock loss at all: 300 MHz gives 1,203, a tie.
  - 330 MHz would give 1,323 GCUPS but needs 10.3 + 0.0276 x 1,323 x 0.962 = 45.4 A, still above the limit.
    G3 needs 5-6 A less at 330; the 4 % saving gives ~1.3 A.
- 20 engines. The only 20-engine build that ever completed, v4_mx (C-slowed), routed at 221 MHz and measured 882.8 on the
  card. Without the C-slow that is ~190 MHz -> 952 GCUPS, or 1,108 even at 221.
  - v4_un20 stuck in placement and v4_rm20 failed routing at the HBM switch.
  - nc engines carry ~5 % more LUT (v3_cell vs v3_cs), so they make the area problem worse, not better.
- 24 engines: ~24.4k LUT each = ~586k LUT before the shell. Not placeable on evidence so far.

## Verdict
STOP, not implemented. The C-slow costs only ~4 % energy per cell, and removing it costs ~14 % of Fmax. On an area-
and clock-limited chip, no engine count that fits beats 1,202.8 GCUPS. The 4 % saving (~1.3 A at 1.2 TCUPS) is far
from the 5-6 A that 330 MHz needs.

Caveat: these are vectorless estimates (12.5 %). Vectorless analysis does not model glitches, which a deeper
single-cycle cell has more of. Real activity would therefore likely shrink the 4 % further.

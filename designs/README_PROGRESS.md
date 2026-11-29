# SWG U50 progress: toward 1.5 TCUPS (AGENT_LOOP.md)

| preset | design | LUT/engine | OOC Fmax | engines fit | projected GCUPS | status |
|---|---|---|---|---|---|---|
| proven | swg_short3cs_a | ~60k (est.) | — | 8 (built) | 523 (measured) | measured baseline |
| tcups | swg_v2 | 67.9k | 149 MHz | 6 | 143 | csim/cosim PASS; HLS est 137 MHz, 257-stage PE staircase |
| v3_flat | swg_v3_flat (it.1: FillLoop latency bound) | 67.6k | 129 MHz | 6 | 124 | csim/cosim PASS; FF -57%, Fmax -13% -> revert standalone |
| v3_cell | swg_v3_cell (it.2: ADiffPES cell) | 53.9k | 305 MHz | 8 | **391** | csim/cosim PASS; kept. Worst: cell -> tb -> BRAM (6 lvl), walker -0.44 |
| v3_cs | swg_v3_cs (it.3: 2-way C-slow fill) | pending | pending | pending | pending | csim/cosim PASS; HLS est 196 MHz (PE64, +6 % LUT); OOC running |

## Log
- 2026-11-28: tcups (swg_v2) csim, csynth, OOC submitted; `slurm/cosim.sh` written (PE=64 / SL=128 smallest legal case).
- 2026-11-29: v2 OOC: worst path is the 22-level PE cell chain. it.1 (v3_flat) removed the staircase: FF 241k -> 103k but Fmax 149 -> 129 (24 levels). it.2 (v3_cell) attacks the cell itself.
- 2026-11-29: it.2 v3_cell OOC 53.9k LUT/engine, 305 MHz -> 391 GCUPS (2.7x v2). it.3 v3_cs (C-slow) csim/cosim pass, OOC running.

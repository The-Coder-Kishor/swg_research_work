# SWG U50 progress: toward 1.5 TCUPS (AGENT_LOOP.md)

| preset | design | LUT/engine | OOC Fmax | engines fit | projected GCUPS | status |
|---|---|---|---|---|---|---|
| proven | swg_short3cs_a | ~60k (est.) | — | 8 (built) | 523 (measured) | measured baseline |
| tcups | swg_v2 | 67.9k | 149 MHz | 6 | 143 | csim/cosim PASS; HLS est 137 MHz, 257-stage PE staircase |
| v3_flat | swg_v3_flat (it.1: FillLoop latency bound) | 67.6k | 129 MHz | 6 | 124 | csim/cosim PASS; FF -57%, Fmax -13% -> revert standalone |
| v3_cell | swg_v3_cell (it.2: ADiffPES cell) | pending | pending | pending | pending | csim/cosim PASS; HLS est 182 MHz (PE64); OOC running |

## Log
- 2026-11-28: tcups (swg_v2) csim, csynth, OOC submitted; `slurm/cosim.sh` written (PE=64 / SL=128 smallest legal case).
- 2026-11-29: v2 OOC: worst path is the 22-level PE cell chain. it.1 (v3_flat) removed the staircase: FF 241k -> 103k but Fmax 149 -> 129 (24 levels). it.2 (v3_cell) attacks the cell itself.

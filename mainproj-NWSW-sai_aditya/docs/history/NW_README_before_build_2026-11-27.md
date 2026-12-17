# NW notes written on 2026-11-27, before the build (moved from NW/README.md)

The status lines in this file are from that day (for example "not yet built"); the final status is in the README of the NW folder and in `report/changes_nw.pdf`. Paths below are the old ones (`nw_uram/...`); see `MOVES.md`.

- `rtl/nw_array.v`: new. Same ports as `sw_array`, so `sw_unit.v` (one-word edit: instance `nw_array`), `sw_top.v`, `sw_axis.v`, `sw_kernel.v`, `nw_wcap.v` and the host are the SW files unchanged. `end_i` / `end_j` report the corner (m, n).
  - PE chain: `nw_chain.v` / `nw_pe.v`, copies of `nw_fast/v4` (short-loop NW PE, no clamp, no best-score tracking).
  - Boundary: first column `u00` = 4'b1101 on stripe 0, 4'b1111 after; top row difference values as in `nw_fast/rtl/nw_array3.v`; score = sum of last-stripe tap values minus (m + 2) as in `nw_fast/v4/tb_nw_chain.v`.
  - Traceback: one 4P-bit URAM word per column (as in `sw_array`); walker starts at (m, n) and emits boundary gaps at i = 0 / j = 0 (as in `nw_array3`).
- `test/gen_nw_vec.c`: `gen_sw_vec.c` with `nw_align` as the golden (same file format). Sets: `v_small` (60 pairs), `v_edge` (128-pair sample of the mode-5 edge set, m = 1..200 across stripe boundaries), `v_mix` (400, first 128 checked by the testbench), `v_200` (120 pairs, m = 200, n about 195).
- Simulation (xsim, `rtl/run_sim.sh`, `rtl/sim_big.sh`, log `test/sim_big_2026-11-27.log`): P = 25; NA = 4 (small, edge, mix, 200, plus hstall on small, edge, mix), NA = 20 NBRAM = 8 (small, edge, mix, 200, mix hstall), NA = 136 NBRAM = 8 (200, mix hstall), NA = 140 NBRAM = 8 (200). All PASS, 0 score / path / tag errors.
- Area (measured 2026-11-27, `test/arr_run.sh`, out of context, 3.0 ns, same flow for both, `results/arr_*`): see `PLAN_NW_2TCUPS.md` section 7.
- Not done: P = 50 simulation (the packed input format in `sw_top` / `sw_hbuild` carries two stripes per beat, which is 200 bits at P = 50 and does not fit a 128-bit beat), 256-bit input path, drain overlap between pairs, full build, card run.

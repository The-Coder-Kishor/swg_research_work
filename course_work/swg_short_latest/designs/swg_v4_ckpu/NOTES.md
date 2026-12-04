# swg_v4_ckpu (notes/swg_v4clk task 3, 2026-12-03): swg_v4_cku + ckp registered packet on the URAM read branch. Gate list = list_swg_v4_ckp.txt (= v4_ck list) + 2 NB2 runs. Second-kernel builds use -Dseq_align_multiple_static=seq_align_multiple_static_u.

# swg_v4_qr: swg_v4_dsfo + registered query-staging shift (one change)
v4_dsfo NB4 OOC (144021, 26.85k LUT/engine, 342 MHz, ~876 GCUPS): worst FillTask path a_qfull_rep -> st_qb (-0.244 ns,
80 % route): the staging shift enable qsh = !qfull && more && qleft > 0 is combinational from the stream state and
selects every qb register (256 x 3 b per engine). Change: decide the shift (psh, pbase, pfin = last base) in a stream's
turn and apply it in its next turn, so the qb mux select is the register a.psh (replicable, no logic in front);
qfull rises when the last base is applied (one stream turn, 2 cycles, later per pair; the token still waits for qfull).
csim list = v4_dsfo's (copy).
## Log
- csim 144148: **CSIM_PASS (46 runs)** (abort = MUT1 SWG_RANGE run, expected). cosim 144149: **COSIM_PASS** (50/50). OOC NB4 144150 running.
- OOC NB4 144150: CU **106,133 LUT = 26.53k/engine**, **372 MHz** (v4_dsfo 342, v4_dsph 363); ~16 engines, chip ~242 MHz,
  **projected 953 GCUPS** -> **kept, new best**. The a_qfull -> st_qb path is gone; worst now FillTask st_pws (the v4_fo
  per-bank store register) -> store BRAM -0.091, WalkTask q_c -> n0 -0.011. Next: v4_dqr = the same change on v4_dsph
  (no fo store).

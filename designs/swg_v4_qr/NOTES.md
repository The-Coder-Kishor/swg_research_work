# swg_v4_qr: swg_v4_dsfo + registered query-staging shift (one change)
v4_dsfo NB4 OOC (144021, 26.85k LUT/engine, 342 MHz, ~876 GCUPS): worst FillTask path a_qfull_rep -> st_qb (-0.244 ns,
80 % route): the staging shift enable qsh = !qfull && more && qleft > 0 is combinational from the stream state and
selects every qb register (256 x 3 b per engine). Change: decide the shift (psh, pbase, pfin = last base) in a stream's
turn and apply it in its next turn, so the qb mux select is the register a.psh (replicable, no logic in front);
qfull rises when the last base is applied (one stream turn, 2 cycles, later per pair; the token still waits for qfull).
csim list = v4_dsfo's (copy).
## Log
- csim 144148: **CSIM_PASS (46 runs)** (abort = MUT1 SWG_RANGE run, expected). cosim 144149: **COSIM_PASS** (50/50). OOC NB4 144150 running.

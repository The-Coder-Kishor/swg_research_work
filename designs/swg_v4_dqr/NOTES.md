# swg_v4_dqr: swg_v4_dsph + the v4_qr registered query-staging shift (one change on the v4_dsph base)
v4_qr (on v4_dsfo) removed the a_qfull -> st_qb fanout and reached 372 MHz / ~953 GCUPS; its new worst path is the
v4_fo store register, which v4_dsph does not have (v4_dsph NB4 363 MHz without fo, v4_dsfo 342 with it). The v4_qr
diff applies to v4_dsph's short_top.cpp with offsets only. csim list = v4_dsph's (copy).
## Log
- csim 144374: **CSIM_PASS (46 runs)** (abort = MUT1 SWG_RANGE run, expected). cosim 144375: **COSIM_PASS** (50/50). OOC NB4 144376 running.

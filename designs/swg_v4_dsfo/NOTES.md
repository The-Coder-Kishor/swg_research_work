# swg_v4_dsfo: swg_v4_dsph + the v4_fo per-bank registered store (one change on the new base)
v4_dsph NB1 (394 MHz) has the fill store BRAM -> words FIFO path as its worst path; v4_fo registered each bank's store
and lifted v4_nh NB4 358 -> 381 MHz at equal LUT. The v4_fo diff applies to v4_dsph's short_top.cpp with offsets only.
csim list = v4_dsph's (copy).
## Log
- csim 144019: **CSIM_PASS (46 runs)** (abort = MUT1 SWG_RANGE run, expected). cosim 144020: **COSIM_PASS** (50/50). OOC NB4 144021 running.
- OOC NB4 144021: CU **107,405 LUT = 26.85k/engine** (v4_fo 33.1k, -19 %), 512 DSP (128/engine), WNS -> **342 MHz**;
  ~16 engines, chip ~222 MHz, **projected 876 GCUPS** (v4_fo 794, +10 %). Worst: FillTask a_qfull_rep -> st_qb -0.244
  (query-staging shift enable, 80 % route), WalkTask w_r -> n2 CE -0.126, AxiW -0.087. Verdict: **KEEP, new best**.
  1 TCUPS at this clock needs 18.3 engines (24.0k LUT/engine) or ~16 engines at ~390 MHz OOC. Next: v4_qr (staging shift).

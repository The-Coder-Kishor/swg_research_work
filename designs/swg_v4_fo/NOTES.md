# swg_v4_fo: swg_v4_nh + per-bank registered store (one change, clock lever)
v4_nh OOC NB4 worst paths (-0.19 .. -0.14 ns, 88-94 % route): the stream-phase register st.ph and the pipeline
enable fan out to ENARDEN / ADDR of all 64 store BRAMs spread over the 256-PE array. Change: each bank group g
registers its store (valid, set, address, word) and writes it to the BRAM one cycle later, so the BRAM pins are
driven by per-bank registers placed next to them. The walker job is issued >= 1 column later than the last store
(csim's SWG_STORE_LATE check counts the actual delayed writes).
## Log
- csim 143873, cosim 143874, OOC NB4 143875 (vs v4_nh NB4: 33.1k, 358 MHz).
- csim 143873: CSIM_PASS (46); cosim 143874: COSIM_PASS (50/50).
- OOC NB4 143875: CU **132,401 LUT (33.1k/engine, = v4_nh)**, WNS -0.023 -> **381 MHz** (v4_nh 358); ~13 engines, chip ~248 MHz,
  **projected 794 GCUPS** (v4_nh 746, +6.4 %). The st_ph/ap_enable -> 64 store BRAM fanout is gone from the worst paths; the
  worst are now spread (FillTask p_vld -> a_more -0.011, WalkTask q_c -> n1 CE -0.016, Gather/LoaderR barely met).
  Verdict: **KEEP** (new best).

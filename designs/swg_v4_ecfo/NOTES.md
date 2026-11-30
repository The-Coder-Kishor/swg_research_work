# swg_v4_ecfo: swg_v4_ec + the v4_fo per-bank registered store (one change on the new base)
v4_fo (on v4_nh) kept the LUT and lifted OOC NB4 358 -> 381 MHz by registering each bank's store (commit the pending
write one group later), taking the st_ph/ap_enable -> 64 store BRAM fanout off the critical path. v4_ec (relative
column carry) cut the fill 3.1 % at NB1. The two touch disjoint parts (store vs carry), so the v4_fo diff applies
cleanly to v4_ec's short_top.cpp (patch, offsets only). csim list = v4_ec's (copy).
## Log
- csim 143978: **CSIM_PASS (46 runs)** (abort = MUT1 SWG_RANGE run, expected). cosim 143979: **COSIM_PASS** (50/50). OOC NB4 143980 queued.
- OOC NB4 143980: 32.1k LUT/engine, **361 MHz** -> ~752 GCUPS. The v4_fo clock gain (358 -> 381 on v4_nh) did NOT carry
  over (+1 % here): the NB4 limit is now spread over FillTask control (a_qleft -0.170, p_vld -> a_more) and the walker
  (w_len -0.095), so part of v4_fo's 381 is likely placement variance. Below v4_fo (794) -> not kept as best; the store
  change is harmless and stays in v4_dsfo.

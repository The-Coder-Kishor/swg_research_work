# swg_v4_ecfo: swg_v4_ec + the v4_fo per-bank registered store (one change on the new base)
v4_fo (on v4_nh) kept the LUT and lifted OOC NB4 358 -> 381 MHz by registering each bank's store (commit the pending
write one group later), taking the st_ph/ap_enable -> 64 store BRAM fanout off the critical path. v4_ec (relative
column carry) cut the fill 3.1 % at NB1. The two touch disjoint parts (store vs carry), so the v4_fo diff applies
cleanly to v4_ec's short_top.cpp (patch, offsets only). csim list = v4_ec's (copy).
## Log
- csim 143978: **CSIM_PASS (46 runs)** (abort = MUT1 SWG_RANGE run, expected). cosim 143979: **COSIM_PASS** (50/50). OOC NB4 143980 queued.

# swg_v4_dsfo: swg_v4_dsph + the v4_fo per-bank registered store (one change on the new base)
v4_dsph NB1 (394 MHz) has the fill store BRAM -> words FIFO path as its worst path; v4_fo registered each bank's store
and lifted v4_nh NB4 358 -> 381 MHz at equal LUT. The v4_fo diff applies to v4_dsph's short_top.cpp with offsets only.
csim list = v4_dsph's (copy).
## Log

# swg_v4_uh: v4_un with half the pointer store in URAM, half in BRAM

## 2026-12-03: it.1, split store (SWG_UH_NURAM banks in URAM)
- Why: v4_qn (store all BRAM) uses 64 RAMB36/engine, BRAM 99 % full at 16 engines, engines scatter, chip clock ~0.7 x
  OOC. v4_un (store all URAM, 16 URAM/engine) frees the BRAM but v4_ur measured -6-9 % OOC clock for the URAM store.
  Hypothesis: half and half (~32 RAMB36 + 8 URAM per engine) relieves BRAM to ~50 % while keeping half the banks on
  the faster BRAM.
- Change (copy of swg_v4_un; csim list = list_swg_v4_un.txt unchanged): the store array `mem[SNBK][2*SDEPTH]` is
  split into `memU[SWG_UH_NURAM][2*SDEPTH]` (ram_s2p, uram, latency 2) and `memB[SNBK-SWG_UH_NURAM][2*SDEPTH]`
  (ram_s2p, bram, latency 2 = BRAM output register). Bank g < SWG_UH_NURAM goes to memU[g], else memB[g-NURAM].
  Both halves keep v4_un's merged-set layout {set, slot, col} and read protocol (write set ph, read set s2 =
  SWG_READ_ALT, credit FIFO, latency 2), so the walker / fill logic is unchanged: only the storage binding differs.
  `-DSWG_UH_NURAM=n` (0..SNBK) is a compile-time switch, default SNBK/2 (4 of 8 at PE 256; 1 of 2 in the PE 64 cosim,
  so cosim exercises both halves). A BRAM bank is 2048 x 128 b = 8 RAMB36 (merged sets), a URAM bank 2 URAM.
- csim 146056: **CSIM_PASS (46 runs)** (abort = the expected mutant run).
- cosim 146057: **COSIM_PASS** (50 pairs, 0 mismatches; memU and memB both instantiated at PE 64).
- OOC 146058: pending.

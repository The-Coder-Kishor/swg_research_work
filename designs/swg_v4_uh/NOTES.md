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
- OOC 146058 (out/ooc/swg_v4_uh_nb4_v2.6, NB4 @ 2.6 ns): CU **101,269 LUT = 25.32k/engine** (v4_un 25.24k, v4_qn
  23.76k), **OOC Fmax 360 MHz** (v4_un 362, v4_qn 379), WNS -0.177, 351 failing endpoints; summary projects ~17 engines,
  chip ~234 MHz, 981 GCUPS (v4_un 987, v4_qn 1,094).
  - Memory per engine (util_hier, FillTask_k): **28 RAMB36 + 4 RAMB18 + 8 URAM** (= 30 RAMB36-eq; a 2048 x 128 b BRAM
    bank packs as 7 RAMB36 + 1 RAMB18). CU: 128 RAMB36 + 18 RAMB18 + 32 URAM (v4_un 16 + 2 + 64, v4_qn 272 + 2 + 0;
    the 16 RAMB36 + 2 RAMB18 outside the engines are m_axi). 16 engines -> ~480 store RAMB36-eq, ~47 % of the 1,028
    kernel-area RAMB36 (v4_qn 99 %).
  - Worst path: FillTask_3 fill staging a_col_1 -> s688 (-0.177, 9 levels, 67 % route), the same broad fill path v4_ur
    it.4 / v4_un show. Store paths: URAM DOUT (OREG used: 0.706 ns clk-to-out) -> 1.0 ns route -> LUT6 / MUXF7 bank
    mux -> words FIFO LUTRAM at -0.164 / -0.142 (9 URAM-source paths in the top list; v4_un 4). No BRAM-sourced path
    in the top list. WalkTask w_r -> n1 -0.146.
- Result: exact; OOC ~ v4_un (360 vs 362, within ~3 % placement noise), still ~5 % under v4_qn. Keeping half the banks
  in BRAM does not buy back the OOC clock: the cost is the mux after the URAM bank read and the broad fill routing, not
  the store type per bank. Its value is only on the chip (BRAM ~47 % instead of 99 %, URAM 8/engine instead of 16), as a
  middle point between v4_qn and v4_un. Chip build not submitted (parent decides).
- Decision 2026-12-04: no chip build. v4_un on the chip (247.8 MHz) lost to BRAM designs at 16 engines, and
  v4_uh's OOC is no better than v4_un's (360 vs 362) with the same URAM-read path on top. Revisit only if
  v4_un20 (146101) shows URAM engine count paying off.

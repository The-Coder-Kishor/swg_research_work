# swg_v4_un: v4_ur (pointer store in URAM, credit FIFO) + v4_nw (1-bank walker windows)
- Why: with the store in BRAM, 16 engines use 1,024 of 1,028 kernel RAMB36 (99 %), so each engine's BRAMs are scattered
  over 7-13 clock regions and the chip clock is only 0.64-0.73 of OOC. v4_ur moves the store to URAM (16 URAM/engine,
  0 store RAMB36). Its OOC clock was 6-9 % lower (326-354 vs ~367 MHz), but OOC cannot show the scatter it removes: it
  was parked without a chip build. v4_nw cuts 2.8k LUT/engine, so ~18 engines fit by LUT once BRAM no longer caps them.
- Made by applying the v4_qr -> v4_nw diff to v4_ur it.4. One hunk (the fill's packet build) conflicted with v4_ur's
  merged URAM read (`rq.g`, `mem[g][ad]`) and was applied by hand with the same 1-bank selection. csim list = v4_ur's.
- csim 146033 **CSIM_PASS (46 runs)**; cosim 146034; OOC 146035 (out/ooc/swg_v4_un_nb4_v2.6). OOC result: **362 MHz**, 25.24k LUT/engine (v4_qn 379: URAM costs ~4.5 % OOC clock; chip decides).
- Chip builds (afterok csim + cosim, SAVE_DCP=1, each -> run/build_rw_card.sh -> card):
  146040 v4_un (16 engines, swg_v4_un_pe256_nb4_nk4_L256); 146041 v4_un18 (18 engines = 6 per CU x 3 CUs,
  swg_v4_un_pe256_nb6_nk3_L256). (146037 / 146038 cancelled: submitted with a stale BUILD_NAME from my shell.)
- cosim 146034 **COSIM_PASS**. 146041 (NB6 NK3) FAILED at compile: FAST_TBOUT=3 static_assert needs N_BLOCKS a power of two. 18 engines rebuilt as NB2 x NK9: **146100** (swg_v4_un_pe256_nb2_nk9_L256); 20 engines NB4 x NK5: **146101** (swg_v4_un_pe256_nb4_nk5_L256). Both -> card.
- v4_un18 (NB2 × NK9) 146100: link FAILED, "run out of port connections on /hmss_0. All 33 connections are used".
  9 CUs × their m_axi ports exceed the U50 HBM switch. 18 engines would need NB ≥ 4 per CU (not a power of two at 18);
  config dropped. v4_un20 (NB4 × NK5) 146101 still running.
- Chip build 146040 (16 engines): auto-scaled to **247.8 MHz**, below v4_qn (251.6, same walker, BRAM store) and
  v4_qx (273.3). Compact URAM placement does not offset the URAM read path (URAM DOUT → bank mux → FIFO) seen in
  OOC. At 16 engines the URAM store loses (~986 GCUPS est.); its only remaining case is more engines (v4_un20 146101).
- Card (pipe_swg_v4_un_pe256_nb4_nk4_L256.log): tput **984.4 GCUPS EXACT**, all sets EXACT, no firewall trip.
  Matches the 247.8 MHz estimate; −9 % vs v4_qx. URAM store not kept at 16 engines.
- 2026-12-04: v4_un20 146101 **CANCELLED** (user request) at 19:10 elapsed. Vivado sat in place_design "Phase 3.4 Place
  Remaining" from 07:17 to 18:30 with no progress (20 engines over-fill the die); it would have timed out at 24 h. No
  xclbin. Even if routed, the 12 V slot power limit (designs/CARD_FAILURE.md) would cap its clock. Thread closed.

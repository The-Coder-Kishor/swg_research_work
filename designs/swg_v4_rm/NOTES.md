# swg_v4_rm: v4_rl with references on the gmem1 m_axi bundle

- **Change (one):** `references` moves from its own bundle (gmem3) to gmem1, which already carries query_lengths,
  reference_lengths and penalties. slurm/build.sh maps references to that bundle's HBM bank (b+1).
- **Why:** 20 engines need NB = 2 (FAST_TBOUT=3 wants a power-of-two NB; NB=5 failed, 146261) x 10 CUs. With 4
  bundles per CU that is 40 HBM switch ports; the U50 HBM switch has 32 (+1 host), link 146268 failed. With 3
  bundles: 30 ports.
- **Why it should not cost throughput:** LoaderR is the only reader of references and also of the lengths; inside
  one dataflow process its reads were already sequential, so sharing the AXI adapter adds no serialisation.
  Bandwidth per CU is far below one HBM port (a few hundred bytes per 65k-cell alignment).
- **Runs (2026-12-06):** 146269 csim, 146270 csynth, 146271 OOC, 146272 chip build of the 20-engine preset v4_rm20
  (after csim), 146273 cosim (preset v4_rm, NB4 NK4 parameters).
- **Win condition:** chip clock above 235 MHz (20 x 235 = 16 x 293.5) at a card peak under the guard limits.
- Results: csim PASS (46), cosim PASS, OOC NB2 CU 346 MHz / 25.0k LUT per engine. Chip build 146272 (2 x 10 CUs)
  FAILED at route: 41,287 node overlaps inside the HBM switch (hmss_0). 30 AXI ports into the HBM crossbar plus
  10 CUs' adapters in SLR0's HBM region cannot be routed. 4 x 5 CUs does not fit either (the fifth CU puts 12
  engines = 576 RAMB36 on one SLR, ~512 free). 20 engines needs either fewer HBM ports per engine or a smaller
  per-engine store.

## Mixed 20-engine build (M7 link 146293, M10 card 2026-12-07)
- Link 146293 done in 11 h 19 min, auto-scaled to 221.2 MHz (rl 293.5); vectorless power 67.0 W (63 W budget).
- Card (guard on, parked on vadd): tput **882.8 GCUPS EXACT**; correct_mix 650.7 / adv 615.0 / edge 9.2 / affedge
  258.1 EXACT; guard peak 57.1 W, 12V 4.52 A, FPGA 51 C. Projection was 20 x 256 x 221.2 x 0.97 = 1,099 GCUPS, so
  ~20 % is lost on top of the clock drop (the NB2 CUs and the host's per-CU split). Verdict: closed, rl stays best.

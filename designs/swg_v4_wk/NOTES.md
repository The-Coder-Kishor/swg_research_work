swg_v4_wk: v4_rl + a walker packet register (placement / path fix from the R1g layout analysis, user request 2026-12-09)
- Finding: the worst setup class on the rl chip (70 of the worst 200 paths in the plain rl build, 79 in impx) starts
  at the words-FIFO address register, goes through the SRL16E storage and then ~6 LUT levels of walker step logic
  (epoch compare, window alignment shift by rr, up / nv muxing) into the window registers: 7 logic levels, ~75 % route.
- F2 (146971, rl relink with placement-aware replication of the FIFO address and in_tok): replicas were created, the
  same class stays worst (60 of 200, now from addr_reg_replica) and the chip lands at 290.6 MHz (rl 293.5). So the
  path is logic depth, not fanout.
- Change (one lever): WalkIter reads the words FIFO into a registered packet pk (valid pv) when pk is empty or being
  consumed; the step consumes pk instead of the FIFO output. Control of the refill uses registers only. The credit is
  returned when the packet leaves the FIFO (pk is one slot outside the FIFO's depth 8, so the fill cannot overrun);
  stale packets are still dropped at consumption by the epoch check (MUT6 / MUT7 unchanged).
- Cost: one cycle more latency per packet (window refill after a restart); the csim cycle model shows whether
  throughput moves. Expectation: the walker path drops from 7 to ~4 levels, so the chip limit moves to the next class
  (fill-internal / walker -> outs, ~ +2-4 % clock).
- Jobs: csim 147001, csynth 147002, OOC 147003, chip build 147004 (after csim), cosim 147005.
- csim 147001 **CSIM_PASS** (46 runs, every mutant caught), cosim 147005 **COSIM_PASS** (pe64 mix n50, 0 mismatches).
- OOC 147003: 358 MHz (rl 358), CU 92.6k LUT (+0.5 %). OOC is not where this path hurt (short routes in one CU); the chip build 147004 decides.
- Chip 147004: **300 MHz met** (the target; v++ reports 300.9 possible), rl 293.5 (+2.2 %). The words-FIFO class is
  gone from the worst 200 paths (rl 70); now the shell boundary (level0_i, 56), walker (69) and fill (39) share it.
  Card run F3b at 300 MHz (plain link, guard 75 W). F3c 147066: relink at a 330 MHz target for the real ceiling.
- F1c (CU pblocks on rl) landed at 290.2 MHz: not combined with wk.

## Card run at 300 MHz (F3b, 2026-12-09): NEW BEST
- results/card/swg_v4_wk_pe256_nb4_nk4_L256: tput **1,202.8 GCUPS EXACT** (rl 1,162.9: +3.4 %, more than the +2.2 %
  clock gain); correct_mix / adv / edge / affedge EXACT. Guard peak 57.1 W / 4.55 A / 46 C. 300 MHz on a plain link
  ran the full 200k-pair tput without the firewall crash of the impx / hbp bundles, which supports the link-settings
  explanation (P1b).
- F4a 147072: wk + CU regions (user question: should one region per CU not help once the other fixes are in?). On
  rl it did not (F1c 290.2 vs 293.5): its limit sat inside an engine, which a CU region (16 clock regions, engines
  already span 6-15) does not shorten, and the region squeezes placement. On wk the worst 200 have 38 hmss_0 (HBM
  switch) and 16 ss_hif paths; CU regions with the per-half HBM port map may shorten those, so it is worth one build.
- F3c 147066 invalid: with a reused XO, `--kernel_frequency 0:330` left impl with a ~106 MHz kernel constraint and the
  clock auto-scaled to 106.5 MHz. The 300 MHz build's own report (300.9 MHz possible) is the ceiling estimate.
- F4a 147072 (wk + CU regions): **296.2 MHz**, below wk alone (300), and hbm_aclk dropped to 430 MHz. The worst paths
  moved into the HBM switch (89 of 200). Same verdict as on rl: one region per CU does not help on this chip. Not kept.

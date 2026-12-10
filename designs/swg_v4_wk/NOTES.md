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

## Utilisation audit (U1, 2026-12-09) and next levers
- Whole chip (routed): LUT 58.7 %, FF 45.4 %, CLB sites 92 / 88 % occupied (SLR0 / SLR1), BRAM 70.6 %, DSP 34.5 %,
  URAM 11.9 %. Kernel: 4 x (92k LUT, 144k FF, 192 RAMB36, 512 DSP). The fill is ~88 % of an engine's LUT and ~96 % of
  its FF: 68 LUT + 121 FF per PE.
- The array itself is busy: 1,202.8 GCUPS = 97.9 % of 16 x 256 x 300 MHz. More GCUPS needs more PEs or more clock.
- The tight resource is CLB sites and routing, not LUTs: 59 % of LUTs fill ~90 % of the CLBs because the placer
  directive (SSI_SpreadLogic_high) spreads logic and the FF-heavy fill (1.8 FF per LUT) packs poorly. This is also
  why more engines (rl20, mixed, wf2) lose clock or fail to route. DSPs (66 % free), URAM (88 % free) and ~400
  RAMB36 sit idle.
- Levers in that order: (1) RTL path fixes (wk -> wk2, then the fill token fanout); (2) placer directives that pack
  instead of spread (F5a-c), HLS target above 300 (F5d); (3) cut FF / LUT per PE (move cell adds / compares into the
  idle DSPs, fewer C-slow registers) so engines pack denser -> shorter nets or more engines; (4) power headroom to
  75 W (P2 measures it).
- P2 sustained power at 300 MHz: 65.8 W mean / 66.0 W peak / 5.23 A (idle 28.2 W). ~9 W left under the 75 W guard.

## Combination relinks at a 330 MHz link target (C1-C5, 2026-12-10)
- User: only card GCUPS counts; combine the levers, and retry gains earlier dropped as too small (1 % of 1.2 TCUPS is
  12 GCUPS). Finding: build.sh never set a link clock, so every link targeted the platform's 300 MHz and capped the
  result at 300 (wk's routed ceiling was 300.9). New LINK_FREQ (--clock.defaultFreqHz); 330 lets Vitis auto-scale to
  the real ceiling, which is then a legal xclbin clock (not an overclock).
- C1 147158 wk XO @330 alone; C2 147159 + impx; C3 147160 + fanout_rl.tcl; C4 147161 impx + fanout; C5 147162 impx +
  fanout + CU regions. Single levers vs C1 and the combinations in one batch. impx crashed the card twice on rl/qc at
  300 (DATA_H2C firewall, recovered by driver reset); if C2/C4/C5 win, the card run decides.
- F5a-c (placer directives) and F5d (HLS 340) still link at 300: their WNS gives the ceiling; the winners get relinked
  at 330 with the levers above. Same for the wk2 XO.
- F3c recheck (2026-12-10): its prescale routed report has clk_kernel_00 at **10 ns (100 MHz)** while v++ called the
  nominal 330 MHz and auto-scaled to 106.5. So `--kernel_frequency` (passed straight to vpl) only renamed the nominal;
  the constraint fell back to 100 MHz. C1-C5 instead go through cfgen (`--clock.defaultFreqHz`, deprecated alias of
  clock.default_freqhz): dr.bd.tcl sets every CU's ap_clk FREQ_HZ to 330000000. The impl constraint is checked when
  C1 reaches placement (remote check of the impl logs on node07).

- **Correction (P3 probe 147175, 2026-12-10):** C1-C5 do NOT target 330. In C1's impl scripts kernel_clock_freqs is
  {ulp_ucs/aclk_kernel_00 is_user_set false freq 300} and the clock wizard requests 300; --clock.defaultFreqHz (and
  --clock.freqHz) only set the CU's ap_clk FREQ_HZ attribute. Only --kernel_frequency sets is_user_set true / freq 330.
  Its constraint comes from write_user_impl_clock_constraint in _vpl_post_init.tcl, whose clock-wizard solver gives
  M/D = 1 here, hence F3c's 10 ns. C1 cancelled (duplicate of R2); C2-C5 left running as 300-target combos.
- Fix: KCLK=<MHz> in build.sh = --kernel_frequency 0:<MHz> + OPT_DESIGN pre-hook (tcl/kclk_override.tcl.in) that
  re-creates clk_kernel_00_unbuffered_net with the right ratio (x33/10 for 330). The post-route scaler then caps at
  <MHz>, not 300, and writes min(<MHz>, ceiling) into the xclbin. K1-K4 (147177-147180): wk, wk2, wk + impx + fanout,
  wk2 + impx + fanout, all at 330. First check: "kclk_override: after period 3.03" in each impl log.

## Layout analysis of wk (R2, 2026-12-10)
- 147169 relinks the wk XO with SAVE_DCP=1 (147004 did not keep its checkpoint); 147170 runs tcl/layout_analysis.tcl on it into out/layout/wk/ for the microarchitecture report. Check that 147169 closes at 300 MHz like 147004 before using its layout as wk's.

### F5b result and K hook check (2026-12-10 03:40)
- F5b (147129, placer ExtraTimingOpt): kernel ceiling 300.1 MHz, capped at the 300 target. Same XO: 4,096 × 300 × 0.979 = 1,202.8 = wk. No gain; not card-run.
- K1/K3 (wk XO, KCLK=330): impl log shows `kclk_override: before period 10.000 ns` -> `after period 3.030 ns`. The real 330 MHz target is now in effect; both are in place_design.

### Builds finished by 12:37, 2026-12-10 (GCUPS = 4,096 PEs × clock × 0.979)
- K1 (wk, real 330 target): 312.5 MHz -> 1,253.1 expected. K3 (wk + impx + fanout_rl, 330): **329.8 MHz** -> 1,322.5 expected. Card runs queued.
- At the 300 target the same levers only raised the ceiling (C4 301.9, C2 300.9, C5 300.7: capped at 300, = 1,202.8). C3 (fanout alone) 293 -> 1,174.9. F5d (HLS 340) 298 -> 1,195.0. R2 300 (layout reference).
- Lesson: impx + fanout was worth +1 MHz of ceiling at a 300 target but +17 MHz over plain wk at a real 330 target (K3 329.8 vs K1 312.5). Judging levers at a capped target hides them.
- Correction: node08 was never unavailable. It is reached over ssh; its Slurm "down*" state does not matter.

### K card runs: DATA clock above 300 MHz fails on the card (2026-12-10 12:37-13:20)
- K1-K4 card runs: every exactness set passes, and the full 200k-pair warm-up output is exact (0 mismatches). The host then crashes 8-13 passes into the 23 throughput passes:
  - K3: "unable to sync BO" plus an AXI firewall 5 (ep_firewall_data_h2c_00) trip and a card reset.
  - K1/K2/K4: SIGBUS.
  - K1 and K4 retried: same.
- Ruled out:
  - Guard: peak 62 W, no trip.
  - Card: the wk recheck was EXACT at 1,203.1.
  - CDC constraints lost by the clock re-creation: K1's clock_interaction matches wk's.
- Decisive probe, using xclbinutil to lower the xclbin's DATA_CLK request, never above the routed clock (run/card_clk_sweep.sh):
  - K1 bitstream at 300 MHz: EXACT, 1,201.6 GCUPS, 23/23 passes.
  - K3 (routed 329.8) at 305/310/315/320: all crash.
- Conclusion: the platform data clock aclk_kernel_00 cannot run above 300 MHz on this U50, even with 25 MHz of routed slack. Presumably the shell memory-interconnect logic on that clock was generated for 300.
- Unofficial CU-timing estimates at the routed clocks: K1 1,248, K3 1,298, K4 1,324 GCUPS. They show what the design would give if a >300 MHz clock domain were usable.
- Next: put the CU on aclk_kernel_01 (the platform's 500 MHz KERNEL clock) with a 330 target, keeping the interconnect on aclk_kernel_00 at 300.

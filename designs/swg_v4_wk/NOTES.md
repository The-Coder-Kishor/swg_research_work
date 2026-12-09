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

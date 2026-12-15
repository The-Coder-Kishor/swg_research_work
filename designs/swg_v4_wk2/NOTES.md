swg_v4_wk2: v4_wk + walker output register (2026-12-09, user: improve the base implementation, then placement)
- Finding (wk chip 147004, worst 200 paths): 48 walker paths (w_len 32, q_c 16) end at the WE of the outs FIFO
  (LUTRAM, next to Gather): emit = stop || len1 % CPW == 0, and stop needs the step decode and c == 0, all in the
  same cycle as the FIFO write.
- Change (one lever): the step writes the output into a register ob (valid ov); the FIFO is written from ob from
  the next cycle on, its WE depends only on ov and the FIFO's own full flag. room = !ov (registered) instead of
  !out.full(). Emits come every CPW = 16 steps, so the extra cycle should not cost throughput. busy includes ov.
- Jobs: csim 147132, csynth 147133, OOC 147134, build 147135 (after csim), cosim 147136.

## Results so far (2026-12-10)
- csim 147132: **CSIM_PASS** (46 runs, mutants caught). cosim 147136: **COSIM_PASS** (pe64 mix n50, 0 mismatches).
- csynth 147133 done. **OOC 147134: CU Fmax 388 MHz** (wk: 358) at the same area (92,552 vs 92,563 LUT): registering the
  outs write removed the CU's worst OOC path class. Chip build 147135 (300 target) running.
- The C1-C5 "330" links turned out to target 300 (wk NOTES, probe P3). wk2 goes to a real 330 target in K2 (147178,
  plain) and K4 (147180, impx + fanout_rl) via the new KCLK option.

### 2026-12-10 results
- 147135 (wk2, 300 target): ceiling 300.1 -> 300 MHz.
- K2 (wk2, real 330): 309.3 MHz. K4 (wk2 + impx + fanout_rl, 330): **330.0 MHz, full target met**. Expected 4,096 × 330 × eff; at wk's 0.979 that is 1,323.3. wk2's card efficiency is unmeasured, so the card run decides.

## 2026-12-16: G3 (wk2, 330 MHz generated CU clock) on the card
- Build 147289: routed WNS +0.008 ns on clk_out1_ulp_clk_wiz_0 (330 MHz), hbm_aclk +0.007.
- Card: exact on every set. A 3-rep unguarded run finished at **1,318.2 GCUPS** (9.94 ms median, eff 0.975, 49.3 A).
  Full 11-rep runs crash with a bus error after 6-7 full passes (49.5-49.6 A), with and without staggered CU starts.
- Cause: AXI firewall 5 (data_h2c) trips on corrupted HBM/interconnect responses once sustained VCCINT is above ~45 A
  (RUNS.md "G3 crash analysis"). Making it run needs ≈ 5-6 A less core current at 330 MHz.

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
- csynth 147133 done. OOC 147134 and chip build 147135 (300 MHz link target) running; the XO is relinked at 330 MHz with the C1-C5 winners once it exists.

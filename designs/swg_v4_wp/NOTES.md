# swg_v4_wp: swg_v4_qr + WalkTask phase fan-out cut (PLAN_2TCUPS C3, one change)

## 2026-12-02: it.1
- Why: on the routed v4_qr chip (out/rw/swg_v4_qr_pe256_nb4_nk4_L256_v251u_chip/rw_report.txt) WalkTask
  `w_phase_fu_210_reg[1]_0` drives 1,007 loads per CU. The window update (A0..A2 = 3 x 256 b, nv) sat inside the
  `else` (phase 2) branch of the phase if-chain, so phase was ANDed into the enable / select of every window bit
  (768) plus acc (64), r / c / rr / len / st / init.
- Change (WalkIter in src/short_top.cpp): the window / nv update moved after the phase if-chain and is driven by
  per-cycle locals `up`, `left`, `got`, `nvc`, `ain` and `nclr` (the request's nv = 0). All default to "hold", and only the
  phase-2 branch (or the phase-1 request, for nclr) sets them. I/O and the scalar state stay in the exclusive branches.
  Bit-identical and cycle-identical to v4_qr. MUT sites unchanged.
- Rejected first try (csim 145768 PASS, cosim 145769 PASS): the whole step ran outside the phase decode, keeping
  nv == 0 outside phase 2. HLS then chained the stream ops (jobs read -> outs write, req write -> nv) in WalkLoop:
  estimated 7.04 ns versus 5.09 ns in v4_qr, and the depth went from 2 to 1. Reverted.
## Log
- csim 145778: **CSIM_PASS (46 runs)** (abort = expected MUT1 run). cosim 145779: **COSIM_PASS** (50/50, 0 mismatches).
- WalkLoop: II = 1 and depth 2 (same as v4_qr). The HLS WalkLoop estimate rose from 5.09 ns to 6.24 ns
  (icmp se -> w.phase store; phase == 0 -> n1), at a 3.333 ns target where both versions already miss, so OOC decides.
- OOC NB4 145787: pending.
- OOC 145787 lost to the /home quota incident (reports 0 bytes). Rerun **OOC 145940** (out/ooc/swg_v4_wp_nb4_v2.6), running.
- OOC 145940 (VCLK 2.6): 26.64k LUT/engine, **378 MHz** (WNS −0.049, 48 failing): +1.6 % on v4_qr's 372, inside the ~3 % noise; the walker no longer appears in the worst paths. Ported together with v4_nw.
- Ported onto v4_qc: see designs/swg_v4_qx (RUNS.md thread J).

# What got SW (Smith-Waterman-Gotoh, affine, full traceback) to 1 TCUPS overlapped on one U50

Result: 1,018.7 GCUPS overlapped end to end (B, 140 arrays, 333 MHz, checkbinx PASS), 1,045 kernel-only. Details: `results/card_2026-11-27_sw13.txt`. (NW's best is still the October 524 GCUPS overlapped; see `PLAN_NW_2TCUPS.md`.)

Order is roughly the order they were found. Each line says what it fixed and how it was found.

## Kernel and design (earlier, see results/card_2026-11-19 to 24 and CHANGES.md)
1. Traceback memory in URAM instead of BRAM, so many more arrays fit (100 arrays 742.8 GCUPS at 317 MHz, then 120 arrays 897.1, 136 arrays 919.7 kernel-only; from the earlier result files).
2. Shorter-loop PE; both clamp outcomes formed in parallel and selected at the end (bit-exact in simulation).
3. Mixed URAM/BRAM arrays once all-URAM scaling ran into URAM-column placement and routing limits (not URAM count: B uses 264 of 640 URAM) (136 = 128 URAM + 8 BRAM, 140 = 132 + 8), with a pblock for the BRAM arrays (`link13/pblk.tcl`).

## Host (2026-11-27 morning; `rtl_v12/host/`, `results/host_changes_2026-11-27.txt`)
4. Queue-ahead launch: the next batch is queued before the current one finishes.
5. Three buffer sets, no per-batch host memcpy, output DMA on its own thread, input DMA for batch i+2 issued after batch i completes (`sw_xrt_host_ov4.cpp`). Overlapped 804.7 -> 908.4 GCUPS, kernel 968.7 -> 976.3.

## The overlap gap (diagnosis, `results/card_2026-11-27_overlap_diag.txt`)
6. Measured, not assumed: host-to-device DMA into the HBM bank the kernel reads (HBM[0]) slows the kernel 1.4-1.9x; device-to-host copies and DMA into a different bank do not (`sw_xrt_host_bank.cpp`, `sw_xrt_host_diag.cpp`). Host memcpy was not the cause.
7. Fix: separate banks in the v++ link (`link13/link.cfg`: `sp=mm2s_1.in:HBM[0:1]`, `sp=s2mm_1.out:HBM[2:3]`); input buffers ping-pong between banks 0/1, outputs between 2/3 (`sw_xrt_host_ov5.cpp`). Overlapped 908.4 -> 946.9 (r13, 293 MHz), gap to kernel-only 1.7-2.1%.

## The clock (found by reading the worst paths, `results/sw13_card_2026-11-27/`)
8. All 40 worst paths ended on reset pins (R) of `xreg` and `p_o`; 75% of path delay was wire; CLBs 94% used while LUT 64% and FF 37%; 33% of PE flip-flops used the reset pin for data.
9. Fix: Verilog attribute `(* extract_reset = "no" *)` on `xreg` and `p_o` (`rtl_v13/sw_pe.v`), which moves the reset data logic into LUTs. Same PE logic and depth. Chain tests: +0.12 to +0.14 ns slack, unchanged LUTs, +2-3% slices; 8 of 8 simulation cases PASS (136 and 140 arrays included). Full build: worst slack -0.373 ns (r13) -> +0.006 ns (B).
10. Removed the post-route net re-route (it made the worst path worse, -0.373 -> -0.406 in r13); replaced by post-route `phys_opt_design -directive AggressiveExplore` (`link13/post_route.tcl`).
11. Tried and dropped: incremental checkpoint reuse (`read_checkpoint -incremental` failed to open the .pb file in this flow).

## Process rules that paid off
- Test ideas on small chain syntheses (25-PE chain, 3.0 ns, out of context) before spending 4-hour builds.
- Verify on the card with checkbinx every time; only quote verified numbers (the 133 MB R=4 output is dropped by the card gate, so R=1 is the verified size).
- Label measured / derived / estimated.

## Possible small change: pipelined result collector (found 2026-11-28 while debugging NW)
- The top result collector in sw_top.v takes one result at a time and holds for about 12-13 cycles per pair. That caps the kernel at f / 12.7 pairs/s = about 1.02 TCUPS at 333 MHz for 200 x 195 pairs, which is SW build B's measured ceiling (kernel 1,045 / overlapped 1,018.7 GCUPS).
- NW fix (simulated, 22 runs, 21 PASS, NA=1 fails on old RTL too): replace the `busy2` hold with a `gap` counter, one take every 4 cycles (a result is 4 x 256-bit beats), and in sw_axis.v raise the result FIFO DEPTH 8 -> 16 with r_ready threshold DEPTH-8. See nw_uram/rtl/sw_top.v and sw_axis.v (backups *_v2_pre_pipe.v).
- Expected effect on SW (derived, not measured): ceiling moves to compute, 140 arrays x 25 PEs x 333 MHz x ~0.98 = about 1.14 TCUPS, so about +9% (kernel ~1,100+). No more than that: SW is at 96% CLB, so more PEs do not fit.
- Needs: patch sw_top.v / sw_axis.v in sw_uram/rtl_v13, rerun the SW sims, a new build, a card run. Not done.

## Outcome (2026-11-28): the pipelined result collector was built and measured
Collector build (job 142720; sw_top.v gap counter, sw_axis.v FIFO depth 16, new movers with 64-beat bursts / 32 outstanding): 1,122.5 GCUPS kernel only, 1,096.3 overlapped (260,000 pairs), 1,103.8 with 520,000 pairs; outputs checked (checkbinx PASS). The derived +9% became +7.6% overlapped. Routed slack -0.063 ns at 333 MHz. Record: `results/sw/card_2026-11-28_sw14.txt`.

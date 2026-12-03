# swg_v4_qc: swg_v4_qr + credit-based words FIFO (PLAN_2TCUPS C2, one change)

## 2026-12-02: it.1
- Why: the v4_qr chip (145360, 237.3 MHz) had its worst path through a words-FIFO full_n into the fill (-0.881 ns @
  300): the walker read's write_nb result stepped the column counter, which addresses the store BRAM next cycle.
- Change (ported from swg_v4_ur it.4, where csim / cosim passed): the fill keeps a credit per words-FIFO slot
  (`st.cr[2]`, 8 at power-on, never reset by a call); a set's read is issued only with a credit, so the write cannot
  fail and full_n no longer feeds the counter. Each walker returns one credit per packet consumed (stale or not) on a
  new depth-8 `crd` stream. csim aborts on an overflow (`SWG_WORDS_OVERFLOW`). Store stays in BRAM, reads unchanged.
- csim PASS (46 runs, mutants caught, 145680); cosim PASS (145681, 0 mismatches). OOC 145682 pending.

# swg_v4_qr: swg_v4_dsfo + registered query-staging shift (one change)
v4_dsfo NB4 OOC (144021, 26.85k LUT/engine, 342 MHz, ~876 GCUPS): worst FillTask path a_qfull_rep -> st_qb (-0.244 ns,
80 % route): the staging shift enable qsh = !qfull && more && qleft > 0 is combinational from the stream state and
selects every qb register (256 x 3 b per engine). Change: decide the shift (psh, pbase, pfin = last base) in a stream's
turn and apply it in its next turn, so the qb mux select is the register a.psh (replicable, no logic in front);
qfull rises when the last base is applied (one stream turn, 2 cycles, later per pair; the token still waits for qfull).
csim list = v4_dsfo's (copy).
## Log
- csim 144148: **CSIM_PASS (46 runs)** (abort = MUT1 SWG_RANGE run, expected). cosim 144149: **COSIM_PASS** (50/50). OOC NB4 144150 running.
- OOC NB4 144150: CU **106,133 LUT = 26.53k/engine**, **372 MHz** (v4_dsfo 342, v4_dsph 363); ~16 engines, chip ~242 MHz,
  **projected 953 GCUPS** -> **kept, new best**. The a_qfull -> st_qb path is gone; worst now FillTask st_pws (the v4_fo
  per-bank store register) -> store BRAM -0.091, WalkTask q_c -> n0 -0.011. Next: v4_dqr = the same change on v4_dsph
  (no fo store).

## 2026-12-01: PLAN_2TCUPS M1 probe, NSLOT 4 -> 2 (pointer-store slots per stream; halves BRAM to 32 RAMB36/engine)
- Hypothesis: 2 slots per stream (double buffer per walker) keep the fill busy, so >18 engines fit in BRAM.
- Change: `-DNSLOT=2` (NSLOT now overridable; slot_t width follows NSLOT, 1 bit for 2 slots: the 2-bit counters
  wrapped at 4 and indexed past the store, which crashed the first probe 145559). Default NSLOT=4 unchanged.
- Numbers (csim cycle model, `slurm/slot_probe.sh`, NB1, 2,000 pairs, rounds; 145559 / 145560):
  full 556,497 -> 695,905 (+25 %); adv 552,249 -> 624,637 (+13 %); mix 557,313 -> 700,585 (+26 %).
  Walkers at 1/3 speed: full 879,667 -> 1,031,975; mix 855,413 -> 1,074,575. All exact, 0 flags.
- Result: **not kept.** With 2 slots the fill waits for the walker; ~-20 % throughput is worse than the BRAM it saves.
  The route past 18 engines is M2 (pointer store in URAM, keeping 4 slots).

## 2026-12-01: PLAN_2TCUPS M2b probe, SWG_READ_ALT (walker reads only the set the store is not writing)
- Hypothesis: if each walker set is read only on the cycles the store commits the other set, both sets fit one 2-port
  URAM per bank (1 write + 1 read per cycle): 16 URAM/engine instead of 64 RAMB36.
- Change: `-DSWG_READ_ALT` (off by default; v4_qr unchanged).
- Numbers (csim cycle model, NB1, 2,000 pairs, 145573 vs 145559): full 556,497 -> 559,207 (+0.5 %); adv 552,249 ->
  555,418 (+0.6 %); mix 557,313 -> 561,996 (+0.8 %); 1/3-speed walkers: -0.3 to -0.4 %. All exact, 0 flags.
- Result: **kept as the basis of swg_v4_ur** (pointer store in URAM).
- Context (survey 145569 on the routed v4_qr DCP): the dynamic region has 516 + 512 RAMB36; 16 engines x 64 use 1,024,
  so BRAM is 99 % full and is the hard 16-engine ceiling; it also forces each engine's BRAMs across the whole SLR.
  Per-CU pblocks (C1, relink 145562) failed DRC for this reason (right halves: 168 / 180 RAMB36 < 256).
- OOC 145682 (VCLK 2.6): CU 109.1k LUT (27.26k/engine, +0.73k vs v4_qr's 26.53k: crd FIFOs + credit counters),
  **360 MHz** (WNS -0.178, 156 failing endpoints). v4_qr samples: 372 (v2.6) and 362 (v2.7), so within the ~3 %
  placement noise. Worst paths moved off the words-FIFO handshake: FillTask st_pws -> pipeline reg, a store BRAM write
  port, st_alive. Projection 923 GCUPS (0.65 x 360 x 16 engines), but the lever targets the chip-only long full_n route
  (-0.881 ns @ 300 on chip 145360) that OOC never shows, so the test is the chip (PLAN_2TCUPS C2: "then chip").
- Chip build 145705 (2025.1, patched platform, SAVE_DCP=1, swg_v4_qc_pe256_nb4_nk4_L256_v251u); pipeline
  run/build_rw_card.sh -> RapidWright -> node08 U50 card run (logs/pipe_swg_v4_qc_v251u.log). Keep if the card is
  EXACT and > 944.6 GCUPS (chip clock > 237.3 MHz).
- Chip build 145705: link completed, kernel clock auto-scaled 300 -> **262.6 MHz** (v4_qr chip 237.3, +10.7 %); hbm_aclk 426.8.
  The wrapper exited after v++ because /home hit its quota (tee to the slurm log failed), so the post-link steps were
  redone by run/salvage_link.sh (slurm job on node06). RapidWright not run (routed.dcp was not saved, same reason).
  Card run on node08 U50: correct_mix / adv / edge / affedge EXACT; tput pending (logs/card_swg_v4_qc_v251u.log).
- **Card run (node08 U50 0000:02:00.1, 2026-12-03): tput 200k full 256x256 pairs EXACT, 15.93 M aln/s = 1043.8 GCUPS
  kernel (v4_qr 944.6, +10.5 %)**; correct_mix / adv / edge / affedge EXACT. Per-call CU time 0.0125 s vs v4_qr 0.0139.
  First run (13:43) was killed with its parent shell after the kernel reps; rerun detached (setsid). KEPT: new best.
- OOC noise sample at VCLK 2.7: 145764 lost to the quota incident; rerun **145935** (out/ooc/swg_v4_qc_nb4_v2.7), running.
- **Relink impx** (placement/route only, same XO as 145705): **145950**, build swg_v4_qc_pe256_nb4_nk4_L256_impx,
  VPP_LINK_EXTRA = phys_opt / route / post-route phys_opt AggressiveExplore, SAVE_DCP=1; pipeline logs/pipe_swg_v4_qc_impx.log
  -> RapidWright -> card. Its routed.dcp also feeds the hard-block placement chain (tools/hbp/NOTES.md).
- **Relink hbp** (hard-block placement, FLOORPLAN=hbp): queued by run/hbp_chain.sh after 145950 (build
  swg_v4_qc_pe256_nb4_nk4_L256_hbp; logs/hbp_chain_swg_v4_qc_hbp.log).
- OOC 145935 (VCLK 2.7): 27.23k LUT/engine, **364 MHz** (WNS −0.046). With 145682 (360): v4_qc ≈ v4_qr in OOC; its gain is chip-only.
- impx relink 145950: chip **271.1 MHz** (+3.2 %; post-route WNS -0.355 @ 3.333, WHS +0.001, hbm_aclk met). Card: all
  4 correctness sets EXACT, but the tput step crashed twice in the host **after** the 11 kernel-timed passes, at the first
  end-to-end pass (try 1: Bus error; try 2: xrt_core::system_error "unable to sync BO: Invalid argument"). The kernel
  output of try 1 (200,000 pairs) compares EXACT (0 mismatches). Kernel pass time 12.1 ms vs 12.5 ms for the 1,043.8 run
  -> **~1,078 GCUPS (estimate, ±0.8 %)**, matching the clock ratio (1,077.6). Not recorded as a result until a clean run.
- Control: the v4_qc v251u build re-run right after on the same card: **1,044.3 GCUPS EXACT**, no crash. So the card is
  healthy and the failure follows the impx build. Try 3 with a firewall / error / dmesg dump: logs/fwcheck_qc_impx.log.
- impx try 3 (logs/card_swg_v4_qc_impx_try3.log + logs/fwcheck_qc_impx.log): same crash (Bus error at the first
  end-to-end pass). Card status right after: **firewall trip, Level 5 DATA_H2C: ERRS_RID|ERRS_BRESP** (host->card DMA
  write path to HBM got an unexpected write / read response), mailbox "Firewall trip: 4". 3 of 3 runs fail at the same
  point; v251u on the same card is clean. Timing per build (post-route): impx kernel -0.355 / hbm_aclk +0.001 (stays at
  450 MHz) / WHS 0.001; the clean builds have hbm_aclk -0.121 (v4_qc v251u), -0.013 (v4_qr impx), -0.122 (v4_qr v251u),
  so their HBM clock was auto-scaled below 450. Hypothesis (unproven): this implementation's dynamic-region HBM
  interconnect is marginal at a full 450 MHz in silicon. Verdict: **build not usable** (the firewall protects the
  shell; a deployment can't rely on it). Its kernel numbers (exact, ~1,078 GCUPS) show the impx gain is real; the
  next implementations of the same settings (146102 alts relink, hbp relink 146044) decide whether it is reproducible
  cleanly.

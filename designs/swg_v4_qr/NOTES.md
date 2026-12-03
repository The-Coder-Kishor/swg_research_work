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

## 2026-12-02/03: relinks of the v4_qr chip XO (builds/swg_v4_qr_pe256_nb4_nk4_L256_v251u) and HLS-clock OOC probes
- Relink **impx** 145761 (phys_opt / route / post-route phys_opt AggressiveExplore): died in route when /home hit its
  quota. Rerun **145942** (swg_v4_qr_pe256_nb4_nk4_L256_impx), running; pipeline logs/pipe_swg_v4_qr_impx.log -> card.
- Relink **pend** 145763 (PLACE_OVERRIDE=ExtraNetDelay_high; 145762 was a mis-submission without the override,
  cancelled): routed WNS -0.806 @ 300 -> ~242 MHz (+2 % on 237.3), then hung 8 h after the quota hit; cancelled, not repeated.
- OOC with the HLS clock at 350 MHz (HLS_PERIOD=2.857, OOC_TAG=h350) and 400 MHz (2.5, h400): 145765 / 145766 lost to
  the quota; reruns **145936** (out/ooc/swg_v4_qr_nb4_v2.6_h350) and **145937** (..._h400), running.
- HLS clock OOCs: h350 145936 **366 MHz** (26.97k LUT/eng), h400 145937 **368 MHz** (27.23k). No gain over 362-372; worst path st_alive is a loop-carried recurrence HLS can't split. CLOSED.
- impx 145942 result: chip **243.1 MHz** (237.3 default settings), card **964.6 GCUPS EXACT** (944.6): the aggressive phys_opt / route / post-route settings give +2.1 % on the same netlist. results/card/swg_v4_qr_pe256_nb4_nk4_L256_impx.

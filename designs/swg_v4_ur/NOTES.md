# swg_v4_ur: v4_qr with the pointer store in URAM (PLAN_2TCUPS M2)

Base: swg_v4_qr (on the U50: 16 engines, 237.3 MHz, 944.6 GCUPS, EXACT). Its NOTES.md is kept below this entry for history.

## 2026-12-01: it.1, store in URAM
- Why: survey 145569 found 1,028 RAMB36 in the kernel area; 16 engines x 64 = 1,024, so BRAM caps the design at 16
  engines and forces each engine's store BRAMs across its whole SLR (per-CU pblocks cannot fit, relink 145562).
- Hypothesis: with walkers reading only the set the store is not writing (csim cycle model: +0.5-0.8 % rounds, 145573),
  both sets of a bank fit one 2-port URAM pair: mem[SNBK][2 * SDEPTH] 128 b, address {set, slot, column},
  1 write + 1 read per cycle -> 16 URAM/engine, 0 store RAMB36. Up to ~34 engines by URAM (544 in the kernel area).
- Change: store array merged and bound to URAM; one walker read per cycle (set s2) instead of one per set.
- csim PASS (46 runs, mutants caught, 145574); cosim PASS (145575, 0 mismatches). OOC 145576 (reports kept in out/ooc/swg_v4_ur_nb4_v2.6_it1): store = 16 URAM/engine (64 per CU), CU RAMB36 16
  (m_axi only; v4_qr: 272). CU 104.2k LUT = 26.06k/engine (-1.8 %), but **OOC Fmax 324 MHz (v4_qr 372)**: WNS -0.485 @ 2.6 ns,
  2,694 failing endpoints. Worst path: URAM DOUT (1.285 ns clk-to-out, no output register) -> bank mux (LUT6 + MUXF7)
  -> words FIFO LUTRAM. Next: store write address (st_pws replica -> URAM ADDR_A, -0.27). Projected 831 GCUPS.

## 2026-12-01: it.2, registered walker read
- Change: the URAM read lands in registers (`st.rb[8]`, `st.rv`, `st.rq1`); the words FIFO write and the column
  counter step happen next cycle from those registers. The pending set is ~s2, which reads again only the cycle after,
  so a failed write rereads the same column: same protocol, one cycle later. +1,024 FF/engine.
- First try hung csim (145587, 10 runs n>=500 spinning): a walker window restart (new request, new epoch) could arrive while
  a packet of the old request was registered; its write then stepped the new request's column counter, skipping that
  column. Fix: send / step only if the request epoch still matches (`cep == st.rq1.ep`).
- csim PASS (46 runs, mutants caught, 145591); cosim PASS (145592, 0 mismatches). OOC 145589 ran the version without the
  epoch check (timing proxy): **354 MHz** (it.1 324, v4_qr 372), 26.91k LUT/engine, WNS -0.228 @ 2.6 ns, 1,743 failing
  endpoints, the top ones all still URAM DOUT -> LUT6 / MUXF7 / LUT6 / LUT6 -> words FIFO. HLS used the URAM's own
  synchronous output as `st.rb`, so the bank mux stayed between URAM and FIFO. Reports: out/ooc/swg_v4_ur_nb4_v2.6_it2a.

## 2026-12-01: it.3, three-stage walker read (R / M / W)
- R reads the URAM (column c, c steps speculatively), M selects the bank pair into a fabric register `pk` the next
  cycle, W writes `pk` to the FIFO two cycles after R (that set's next read slot). A failed write rewinds c to pk's
  column and cancels that cycle's read of the same set (bubble of 2 slots per full FIFO). Epoch checked at M and W.
- csim PASS (46 runs, mutants caught, 145594); cosim PASS (145595, 0 mismatches). OOC 145596 pending.
- Cycle probe 145597 (n 2000, NB1, exact, 0 flags): full 559,587 / adv 555,684 / mix 563,116 rounds = +0.6 / +0.6 / +1.0 %
  vs v4_qr (556,497 / 552,249 / 557,313), +0.1 / +0.1 / +0.2 % vs the one-stage M2b probe. Slow walkers: 874,850 /
  577,146 / 852,547 (no worse than v4_qr).
- OOC 145596: **347 MHz** (worse than it.2's 354), 26.61k LUT/engine, WNS -0.284, 739 failing endpoints. Path now URAM DOUT
  (1.285 ns, no output register) -> 0.985 ns route -> LUT6 / MUXF7 / LUT6 / LUT6 -> pk register. The URAM clock-to-out plus
  the route out of the URAM column leave no room for the mux: the URAM output register (latency 2) is needed.
  Reports: out/ooc/swg_v4_ur_nb4_v2.6_it3.

## 2026-12-02: it.4, credit-based words FIFO + URAM latency 2
- The fill keeps a credit per words-FIFO slot (`st.cr[2]`, 8 at power-on, never reset by a call); a read is issued only
  with a credit, so the FIFO write cannot fail and nothing loop-carried waits on it. The walker returns one credit per
  packet it consumes (stale or not) on a new depth-8 `crd` stream. `bind_storage ... latency = 2` (URAM OREG); the read ->
  bank mux -> FIFO path is feed-forward, so HLS pipelines it. Removes it.3's speculation / rewind. csim aborts on an
  overflow (`SWG_WORDS_OVERFLOW`).
- csim PASS (46 runs, mutants caught, 145606); cosim PASS (145607, 0 mismatches). Cycle probe 145608: full 559,231 /
  adv 555,424 / mix 562,022 (+0.5 / +0.6 / +0.8 % vs v4_qr); slow walkers 874,313 / 576,575 / 850,556.
- OOC 145610: **326 MHz**, 28.24k LUT/engine (+6 %: FillTask 20.3k vs 19.1k in it.3), WNS -0.466, **40,321** failing
  endpoints. FillLoop II 1, depth 3 (same as before). The worst paths are no longer URAM: walker shifter (w_r -> n1),
  fill staging (a_col -> s688), metas full_n: a broad placement / routing loss, not one path. Reports: _it4.
- Noise check (same RTL, a second placement sample at VCLK 2.7): v4_qr 145620 and v4_ur it.4 145621. Decides whether
  the 324-354 MHz spread of it.1-it.4 against v4_qr's 372 is the URAM store or run-to-run placement.
- Result: v4_qr 362 MHz @ 2.7 (WNS -0.061, 20 failing endpoints; 372 @ 2.6), v4_ur it.4 340 MHz @ 2.7 (WNS -0.240,
  4,548 failing; 326 @ 2.6). Two samples each: v4_qr ~367, v4_ur it.4 ~333, it.1-3 324-354. **The URAM store costs
  ~6-9 % OOC clock** (and it.4 +6 % LUT), beyond placement noise (~3 %).
- Decision: park v4_ur. At 16 engines it is slower than v4_qr; it only pays once the engine is small enough for
  > 17 engines (~-10 % clock against +6 % engines or more). Next: shrink the engine on the v4_qr base (PLAN_2TCUPS
  A1 / A4 / A3 / A5), which helps at 16 engines too (less routing per engine), and revisit the store (URAM it.2, or
  fewer pointer bits) when the LUT budget allows > 16 engines.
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

## 2026-12-03: first chip build of it.4 (un-parked)
- OOC can't show the BRAM-scatter loss that the URAM store removes (chip/OOC ratio 0.64-0.73 with BRAM at 99 %), so
  the chip decides. Chip build **146039** (swg_v4_ur_pe256_nb4_nk4_L256, SAVE_DCP=1) -> RapidWright -> card
  (logs/pipe_swg_v4_ur_pe256_nb4_nk4_L256.log). 146036 cancelled (stale BUILD_NAME). Follow-ups: designs/swg_v4_un.
- Chip build 146039 (it.4, 16 engines) FAILED after 10.8 h: "Design is not legally routed, 645 node overlaps". Not
  rerun: v4_un (the same URAM store plus the narrow walker) routed at 247.8 MHz and lost to BRAM designs.

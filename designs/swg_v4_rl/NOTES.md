swg_v4_rl: v4_qx + bin flag relocation (3-bit pointers)
- Hypothesis (course_work lemma A, exact on the card in the SWG-long design): store each cell's OUTGOING gap flags
  (nI = fio, nD = fdo, both computed in that cell's stage 2) instead of the incoming fL/fU. LEFT (H = I) forces
  nI = extend, UP forces nD = extend, so 8 codes = 3 bits. Store 128 -> 96 b words: 64 -> 48 RAMB36/engine; fI/fb/fLm/fUm
  registers become dead; deskew and walker windows -25 %.
- Walker: an INS step leaves state PI, a DEL step PD; the cell moved into resolves it (nI / nD of that cell: extend
  -> INS / DEL step, open -> MM step on that cell). Emitted path codes identical to qx. Flags at row/col 0 are never
  needed (r == 0 / c == 0 stops before moving).
- csim 146179 CSIM_PASS (46 runs, all mutants caught), cosim 146180 COSIM_PASS, OOC 146181, chip 146182 (after csim+cosim).
- OOC 146181: 358 MHz (qx 359). CU: LUT 95,629 -> 92,138 (-3.6 %, 23.0k/engine), FF 152,159 -> 143,406 (-5.8 %),
  RAMB36 272 -> 208 (-16 per engine, as predicted), SRL 9,476 -> 8,470, LUTRAM 1,371 -> 763. KEEP. Chip 146182 running.
- Chip 146182: auto-scaled to **293.5 MHz** (qx 273.3, +7.4 %); routed CU 91.9k LUT (qx 95.1k). BRAM 99 % -> ~75 % lets
  the engines place more compactly, as hoped. Timing ceiling 293.5 x 16 x 256 x 0.972 ~ 1,168 GCUPS, but the card is
  slot-power bound (qx: ~0.20 W/MHz, safe ~265-273 MHz): next = tools/power_sweep.sh at 200/230/250 MHz, then pick the
  clock that keeps 12 V <= ~5.2 A sustained. Card busy with another user's xclbin (60 W) on 2026-12-05.

## Card power sweep (2026-12-05, card run, no slurm id)
- tools/power_sweep.sh swg_v4_rl_pe256_nb4_nk4_L256 "200 230 250", guard on, parks on vadd after each clock.
- Host binary and the n200000 data reused from the qx card run (host sources and include/ identical).
- Reference qx (tools/power_sweep_summary.py): load mean = 11.6 W + 201 mW/MHz; 62.2 W at 250 MHz, 4.92 A.
- Result (no guard trip, parked on vadd): 200 / 230 / 250 MHz -> load 54.2 / 57.8 / 60.5 W, 12V peak 4.27 / 4.57 /
  4.78 A, FPGA 71 / 64 / 58 C. The card started at 75 C (another user's 60 W-idle xclbin) and cooled during the sweep,
  so the low clocks read high (leakage); the fit slope (125 mW/MHz) is not usable. At 250 MHz rl is 1.7 W below qx
  (62.2 W at 53 C) despite running 5 C hotter: the 3-bit store (16 fewer RAMB36 per engine) lowers dynamic power.
- Projection with qx's slope (201 mW/MHz): 275 MHz ~65.5 W, 280 ~66.5 W, 293.5 ~69 W (too much).
- Next: full card benchmark at 275 MHz (same sustained budget as qx at 273.3), then 280 if the guard peak leaves room.

## Card run at 275 MHz (2026-12-05): NEW BEST
- results/card/swg_v4_rl_pe256_nb4_nk4_L256_clk275: tput **1,105.4 GCUPS EXACT** (+2.1 % over qx 1,082.8 at 273.3
  MHz); correct_mix / adv / edge / affedge EXACT. Guard peak 58.9 W, 12V 4.67 A, FPGA 54 C (the benchmark is bursty, so
  the peak sits ~6 W under the sustained-sweep projection). Parked on vadd.
- Next: 285 MHz (projected peak ~61 W), waiting for user approval.

## Card run at the full 293.5 MHz (2026-12-05, user request): NEW BEST
- results/card/swg_v4_rl_pe256_nb4_nk4_L256: tput **1,162.9 GCUPS EXACT** (+7.4 % over qx 1,082.8, +5.2 % over the
  275 MHz cap); correct_mix / adv / edge / affedge EXACT. Guard peak 55.7 W, 12V 4.43 A, FPGA 45 C, no trip.
- The peak is below the 275 MHz run's 58.9 W because the card started cool (45 C vs ~54 C): leakage is a large part of
  the power. The 285 MHz step (L3e) is superseded.

## Next steps started (2026-12-05, user request)
- 146260: relink of the rl XO with impx settings + SAVE_DCP=1 (swg_v4_rl_pe256_nb4_nk4_L256_impx).
- hbp chain on that checkpoint (run/hbp_chain.sh, HBP_BENCH=0, CARD=0) -> swg_v4_rl_pe256_nb4_nk4_L256_hbp.
  Ceiling 300 MHz (~1,190 GCUPS). Card run by hand, guarded.
- 146261: preset v4_rl5 = 5 engines per CU (20 engines). Mechanism: rl's store needs 48 RAMB36 per engine, so 20
  engines use 960 (qx's 16 used 1,024); LUT ~23k/engine. Power estimate: 16 engines at 293.5 MHz peaked 55.7 W
  (~28 W idle), so ~1.7 W per engine dynamic; 20 engines at ~270 MHz -> ~59 W. Wins if the chip clock stays
  above 235 MHz (20 x 235 = 16 x 293.5).
- run/build_rw_card.sh: CARD=0 skips the automatic card run.
- 146261 (v4_rl5, NB=5) FAILED at HLS: FAST_TBOUT=3 packs N_BLOCKS 3-bit codes per output beat and static_asserts
  that N_BLOCKS is a power of two. Replaced by preset v4_rl20: NB=2 x NK=10 CUs (5 per SLR), job 146268. Cost: 10
  copies of the CU glue (loaders, gather, 3 HBM ports each) instead of 4. NB=4 x NK=5 was rejected: CU 5 would
  put 12 engines (576 RAMB36) on SLR0, which only has ~512 free for engines.
- 146268 (v4_rl20, 2 x 10 CUs) FAILED at link: 4 m_axi bundles per CU -> 40 HBM switch ports > 32. Follow-up: designs/swg_v4_rm (references on gmem1, 3 ports per CU).

## impx relink and hard-block placement (2026-12-06)
- 146260 impx relink of the rl XO: **300 MHz met, no auto-scaling** (plain rl 293.5). Card run L4c.
- hbp chain: export 146275, tools/hbp_place.py (2,816 sites), relink 146276 with impx settings: **294.8 MHz**, i.e.
  worse than impx alone. With 48 RAMB36 per engine and BRAM at 57 %, Vivado's own placement is already compact
  enough; forcing blocks into bisected regions (some engines went 4 -> 8 clock regions) costs more than it saves.
  Not taken to the card.
- Card run of impx (2026-12-06): the 4 correctness sets EXACT, then the 200k-pair tput crashed (host Bus error)
  after many normal ~10.8 ms passes. dmesg: DATA_H2C AXI firewall trip, then a driver PCI reset; card recovered and
  was parked on vadd. Unlike the 2026-12-04 hbp failure there was **no** "critical temperature or power event" and
  power was low (57.8 W, 47 C), and routed timing is clean (WNS 0.000, hold +0.007). Common factor with the v4_qc
  impx build (same trip): the impx link settings (post-route phys_opt AggressiveExplore). Cause unknown; the impx
  bundle is not used. Best stays plain rl at 293.5 MHz, 1,162.9 GCUPS.

## power_opt and compact HBM map (2026-12-07, M3b/M6b/M8)
- power_opt_design relink (146286): 293.5 MHz. Card at 250 MHz: load 58.7 W vs 57.8 W for plain rl, but 4 C hotter;
  after the leakage correction no measurable saving. Not used.
- HBMMAP=compact relink (146291, all CUs on HBM[0..2]): 300 MHz met, but on the card kernel throughput falls 36 %
  (625 vs 974 GCUPS at 250 MHz; per-CU kernel times spread 7.6 ms) because the CUs share three HBM channels. The
  1.8 W lower load is just less work; energy per cell is higher. Not used. Per-CU HBM channels stay.
- Full card run of the compact build at 300 MHz (M8d): all sets EXACT, tput 659.5 GCUPS at 57.7 W peak, i.e. 43 %
  below rl at 293.5 MHz. The extra clock does nothing while the CUs wait on the shared HBM channels.

## Sustained power at full clock (M9, 2026-12-07)
- setclk 293 MHz, 10 s of back-to-back kernel passes: load 65.1 W mean / 65.4 W peak, 5.18 A, 41 C, idle 28.2 W,
  1,098.6 kernel GCUPS. The full correctness+tput runs reported 55.7 W peak because the host leaves gaps between
  launches. Energy efficiency: 16.9 GCUPS/W (board), 29.8 GCUPS/W above idle.
- This is the slot limit already. A 20-engine build at the same power needs ~235 MHz (~1.16 TCUPS): more engines
  only help if the energy per cell falls.

## Report and layout analysis (R1, 2026-12-07)
- reports/swg_report.html (built by tools/make_report.py from reports/swg_report.src.html + reports/data/history.json):
  every experiment, lineage flowchart, systolic SWG simulation (checked against tools/swg_ref.py on 400 pairs, 0
  mismatches), power explorer, GCUPS/W comparison with CUDASW++4.0 / MMseqs2-GPU (abstract-level figures; full
  texts blocked), layout views.
- Layout data comes from tcl/layout_analysis.tcl on the impx routed checkpoint (job 146313). The per-cell binning
  loop is slow (Tcl dicts over every placed primitive); the report is committed without it and regenerated when it lands.
- Headline efficiency (2026-12-07, for the report and slides): 1,162.9 GCUPS (200k-pair EXACT kernel figure) / 65.1 W
  sustained kernel-on board power = **17.9 GCUPS/W** (31.5 above idle, ~32 pJ/cell), the same pairing GPU peak figures
  use. 16.9 is the conservative pair measured inside the M9 power run (sustain mode, 1,098.6 GCUPS).
- Layout analysis (R1g, job 146320, impx routed DCP; reports/swg_report.html#layout): engines span 6-15 clock regions
  (median 10); 6 of 32 walkers sit more than a clock region from their fill; the two CUs of each SLR interleave
  (CU 2/4: 436 mixed bins, CU 1/3: 330). Worst 200 setup paths: 79 start at the **words FIFO** address register
  (fanout ~100) and pass its SRL16E storage into the walker (not the deskew, as assumed before), 60 go walker -> outs
  FIFO, 42 stay inside a fill (longest: in_tok_reg fanout 353 stretched across scattered cu2/FillTask_3). Levers if
  clock ever matters again: registered LUTRAM words FIFO or per-slice address copies; soft pblocks per CU/engine.
  Tooling note: in Vivado Tcl, reading a large dict/list costs a copy (~190 ms for 1.4 M elements); use arrays.

## Power cap lifted to the card rating (P1, 2026-12-09, user decision)
- User: "if a run can beat current best with some extra power more than 66W it should be allowed to run". The guard
  stays on (it is what stops the card's own latching protection) with limits at the U50's 75 W rating: PMAX=75
  I12MAX=6.25 TMAX=85 (run/card_run.sh now passes PMAX / I12MAX / TMAX through).
- The best run (1,162.9 GCUPS at 293.5 MHz) never hit the 66 W guard: it ran at the timing limit, so lifting the cap
  only helps bundles that close at a higher clock. Only untried one in timing: hbp, 294.8 MHz (+0.4 %). impx (300 MHz)
  is left out: it crashed with an AXI firewall trip at 57.8 W, not a power problem. Overclocking beyond timing still
  needs the user's explicit OK.
- P1 result: the 4 correctness sets EXACT, then the tput run crashed exactly like impx (host Bus error, AXI firewall
  trip, PCI reset) at a guard peak of 57.1 W / 4.55 A / 47 C. The power limit was never approached. hbp was relinked
  with the impx settings, so every bundle with those settings (qc impx, rl impx, rl hbp) has crashed this way and no
  bundle without them has. No in-timing bundle beats 293.5 MHz plain rl; higher clocks need overclocking (user OK).

## Why the hbp / impx bundles crash (P1b, 2026-12-09)
- dmesg: AXI Firewall 5 (ep_firewall_data_h2c) tripped with status 0x100010 = ERRS_RID | ERRS_BRESP (decoded with
  the bit table in XRT's driver/xocl/subdev/firewall.c). The memory side of the host-DMA path returned responses with
  IDs / write responses that do not match any request: corrupted traffic, not a hang and not power (peak 57.1 W).
  xclmgmt then reset the card over PCI; the host's mapped buffers disappeared, hence the Bus error.
- Every crash (qc hbp, qc impx, rl impx, rl hbp) is a relink with the aggressive impx flow at 292-300 MHz, and each
  died after 12-14 full-load tput passes; plain rl (293.5) and the plain 300 MHz hbmc link (lighter HBM traffic) do
  not crash, nor did impx at 243 MHz (B1). Hypothesis: the post-route re-optimisation leaves a marginal path in the
  HBM / DMA interconnect (hbm_aclk slack +0.02-0.04 ns) that fails under full load. Consequence: placement fixes F1/F2
  use plain link settings.

## Placement fixes from the layout analysis (F1 / F2, 2026-12-09, user request)
- F2 146971 (_fo): tcl/fanout_rl.tcl after placement replicates the words-FIFO address registers (fanout ~100) and
  the fill token in_tok_reg (fanout 353), the two drivers behind 121 of the worst 200 paths. One change: hook only.
- F1 146972 (_fpcu): FLOORPLAN=cu (one pblock per CU = half of its SLR) against interleaved CUs (R1g: 330-436
  mixed bins) and scattered engines. Plain rl clock 293.5 MHz; success = higher chip clock with the card stable.
- Next if one helps: combine them; then per-engine soft regions / walker-next-to-fill (needs the words FIFO fixed first).
- F2 result: 290.6 MHz (rl 293.5); replicas created, but addr_reg_replica -> SRL16E -> 6 LUTs stays the worst class:
  the path is logic depth. Follow-up = RTL: designs/swg_v4_wk (walker packet register).
- F1 failed at the place DRC: BUFGCE cells from opt_design inside the CU pblocks (HDPR-18) and too few BRAM sites in
  the right half of SLR0 (336 < 384). F1b 147000: tcl/floorplan_cu.tcl adds the CU's primitives except BUFG* and
  takes the SLR0 split column from FP_SPLIT0 (3).
- F1b 147000 failed the same DRC on pb_cu4 (SLR1 right half: 360 < 384 BRAM sites). F1c 147020: both splits at X3.

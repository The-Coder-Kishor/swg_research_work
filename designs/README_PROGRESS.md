# SWG U50 progress: toward 2 TCUPS (AGENT_LOOP.md, plan: [PLAN_2TCUPS.md](PLAN_2TCUPS.md))

**Latest on-device result:** v4_qr, 16 engines, 237.3 MHz, **944.6 GCUPS kernel, bit-exact** (2026-12-01): see [reports/U50_v4_qr_2026-12-01.md](../reports/U50_v4_qr_2026-12-01.md).

| preset | design | LUT/engine | OOC Fmax | engines fit | projected GCUPS | status |
|---|---|---|---|---|---|---|
| proven | swg_short3cs_a | ~60k (est.) | — | 8 (built) | 523 (measured) | measured baseline |
| tcups | swg_v2 | 67.9k | 149 MHz | 6 | 143 | csim/cosim PASS; HLS est 137 MHz, 257-stage PE staircase |
| v3_flat | swg_v3_flat (it.1: FillLoop latency bound) | 67.6k | 129 MHz | 6 | 124 | csim/cosim PASS; FF -57%, Fmax -13% -> revert standalone |
| v3_cell | swg_v3_cell (it.2: ADiffPES cell) | 53.9k | 305 MHz | 8 | **391** | csim/cosim PASS; kept. Worst: cell -> tb -> BRAM (6 lvl), walker -0.44 |
| v3_cs | swg_v3_cs (it.3: 2-way C-slow fill) | 51.1k | 356 MHz | 8 | **456** | csim/cosim PASS; kept. Fill 43.2k (168 LUT/PE) = 85 % of engine; timing flat (staging ctl -0.21) |
| v3_hacc | swg_v3_hacc (track: H accumulated in carry) | 47.7k | 368 | ~9 | ~531 | branch; csim/cosim PASS; OOC: FillTask 40.1k LUT (38.7k logic, ~151/PE) vs v3_cs 44.0k (-8.8 %); savings confirmed -> ported in v4_nh |
| v3_dsp | swg_v3_dsp (track: stage-2 subs on 1 DSP/PE) | 45.7k | 323 | ~9 | ~466 | branch; OOC: FillTask 38.2k (-13 % vs v3_cs) but Fmax -9 % (fabric path z -> yU, -0.50 ns); not merged into v4_nh (its lanes are already 3-5 b, so the DSP saving shrinks while the clock cost stays); kept as lever-8 reference |
| v4_fix / v4_nb8 | swg_v4_fix (v3_cs + compile-time scoring; NB4xNK4 / NB8xNK2) | 44.4k (NB4) / 43.4k (NB8) | 372 / 270 | ~9 / ~10 | ~536 / ~433 | csim PASS (46, mutsc caught), cosim PASS; OOC NB4: FillTask 36.6k (-17 % vs v3_cs routed, HLS said -4 %); NB8: -1k/engine but route-limited clock (CU qws FIFO) |
| v4_narrow | swg_v4_narrow (lever 1: unsigned-offset fields at compile-time widths) | — | — | — | — | csim PASS (range asserts clean), cosim PASS; HLS -3.4 % vs v4_fix; OOC deferred |
| v4_nh | swg_v4_nh (v4_narrow + v3_hacc port) | 33.1k | 358 | ~13 | ~746 | csim/cosim PASS; OOC: FillTask 25.0-25.5k (~98 LUT/PE), walkers 2.8k/engine, shared glue ~5k/engine; worst path BRAM->words FIFO (-0.19 ns) (kept) |
| v4_sp | swg_v4_sp (v4_nh + s'' fold in precompute) | (NB1 fill 25.08k vs 25.24k) | 390 (NB1) | — | — | csim/cosim PASS; routed -0.6 %: neutral, not kept |
| v4_fifo | swg_v4_fifo (v4_nh + words FIFOs as SRL) | (NB1 CU 39.4k vs 39.1k) | 352 (NB1) | — | — | csim/cosim PASS; no LUT saving, -10 % clock: not kept |
| v4_nh NB8 | swg_v4_nh, NB8xNK2 (glue over 8 engines) | 32.1k | 287 | ~13 | ~597 | OOC 143813: -3 % LUT/engine vs NB4 but 287 MHz (glue/route across 8 engines) -> not kept; NB4 stays |
| **v4_fo** | swg_v4_fo (v4_nh + per-bank registered store) | **33.1k** | **381** | ~13 | **~794** | csim/cosim PASS; OOC 143875: same LUT, store-BRAM fanout off the worst path, +6.4 % -> **kept, new best** |
| v4_ec | swg_v4_ec (v4_nh + relative carry e = cm - H) | 31.9k (-3.6 %) | 357 | ~13 | ~744 | csim/cosim PASS; OOC NB4 143977; kept as LUT base (v4_dsph builds on it) |
| v4_ecfo | swg_v4_ecfo (v4_ec + v4_fo store) | 32.1k | 361 | ~13 | ~752 | csim/cosim PASS; OOC 143980: fo clock gain did not carry over (control/walker paths now limit) -> not best |
| **v4_dsph** | swg_v4_dsph (v4_ec + carry adds in DSP48E2, 2 rows/DSP) | **26.72k** | **363** | **~16** | **~931** | csim/cosim PASS; OOC NB4 144018; 128 DSP/engine; **kept, new best** |
| v4_dsfo | swg_v4_dsfo (v4_dsph + v4_fo store) | 26.85k | 342 | ~16 | ~876 | csim/cosim PASS; OOC 144021; kept as a variant (fo store gives no gain on this base) |
| **v4_qr** | swg_v4_qr (v4_dsfo + registered query-staging shift) | **26.53k** | **372** | **~16** | **~953** | csim/cosim PASS; OOC 144150; **kept, new best**; **on U50: 237.3 MHz, 944.6 GCUPS, EXACT** ([report](../reports/U50_v4_qr_2026-12-01.md)) |
| v4_ds2 | swg_v4_ds2 (v4_dsfo + stage-2 subtractions in DSP lanes) | NB1 CU 37.1k (+15 % vs v4_dsph) | 396 (NB1) | — | ~697 (NB1) | csim/cosim PASS; 4-bit adds are cheaper in fabric than DSP + operand muxes -> **not kept** (agent) |
| v4_ax | swg_v4_ax (v4_dsph + slimmer m_axi adapters) | 26.73k | 367 | ~16 | ~941 | OOC 144220: LUT unchanged, clock noise; not kept |
| v4_dqr | swg_v4_dqr (v4_dsph + v4_qr staging shift, no fo store) | 26.65k | 376 | ~16 | ~964 | csim/cosim PASS; OOC 144376: tie with v4_qr (noise) |

## Status report (2026-11-30)
Projection = engines x 256 x chip clock x 0.963, chip clock = 0.65 x OOC Fmax (cap 300), engines = 440k / LUT per
engine (slurm/ooc.sh). Values in *italics* are predictions for runs not finished yet, not measurements.
- **Best measured projection: v4_nh, ~746 GCUPS** (33.1k LUT/engine, 358 MHz OOC, ~13 engines). No build yet: the
  rule is >= 1 TCUPS projected, which needs ~25k LUT/engine at ~233 MHz chip clock (or ~27k at ~250 MHz).
- **Measured card baseline: 523 GCUPS** (proven, swg_short3cs_a, 8 engines at 264 MHz).
- Done this round: v3_hacc (kept, ported), v3_dsp (not merged: clock), v4_fix (+17 % fill saving after routing),
  v4_narrow + v4_nh (fill 25.2k = ~98 LUT/PE, target met), ablation probes (carry 4.6k, s' 3.9k, pointers 2.7k,
  core cell ~14k), v4_sp (neutral), v4_fifo (worse), v4_nb8 (route-limited), host KB 1250 -> 3125 (lever 6,
  ~+2 % on the card only).
- In process: v4_nh NB8, v4_fo (clock), v4_ec / v4_dsph (H path on DSPs, worktree agent).
- *Predicted combination* (v4_nh + v4_fo + v4_dsph if each holds + KB 3125): ~29k LUT/engine, ~380 MHz -> ~15
  engines -> *~900-930 GCUPS*. 1 TCUPS still needs one more ~10 % LUT cut or per-SLR floorplanning lifting the
  chip clock above 0.65 x OOC.
- Not pursued, with reasons: Huffman / ternary pointer coding (saves BRAM, not LUT; adds decode in the walker's
  serial loop); more HBM channels (traffic is ~1-2 % of HBM bandwidth; more ports cost LUT); 2 rows per PE (cost is
  per cell, not per PE, here).

## Log
- 2026-11-28: tcups (swg_v2) csim, csynth, OOC submitted; `slurm/cosim.sh` written (PE=64 / SL=128 smallest legal case).
- 2026-11-29: v2 OOC: worst path is the 22-level PE cell chain. it.1 (v3_flat) removed the staircase: FF 241k -> 103k but Fmax 149 -> 129 (24 levels). it.2 (v3_cell) attacks the cell itself.
- 2026-11-29: it.2 v3_cell OOC 53.9k LUT/engine, 305 MHz -> 391 GCUPS (2.7x v2). it.3 v3_cs (C-slow) csim/cosim pass, OOC running.
- 2026-11-29: it.3 v3_cs OOC 51.1k LUT/engine, 356 MHz -> 456 GCUPS. Two parallel area tracks (v3_hacc, v3_dsp) on branches, OOC running. 1 TCUPS at ~231 MHz chip needs ~18 engines = ~25k LUT/engine (fill ~78 LUT/PE).
- 2026-11-29: v4_fix (user-written, lever 2/3) compiles as-is; csim PASS 46 runs incl. v4_mutsc caught. hlsdiag.sh now passes EXTRA_DEFS. cosim + OOC (NB4, NB8) submitted.
- 2026-11-29: v4_fix cosim PASS, HLS -4 %. Lever 1 (v4_narrow) csim/cosim PASS but HLS only -3.4 %: the 11-bit H path is ~1/4 of the fill operator LUT, so v3_hacc is merged next (v4_nh).
- 2026-11-29: v3_hacc OOC (143701): 47.7k LUT/engine (-6.7 % vs v3_cs), 368 MHz, ~531 GCUPS. FillTask routed 40.1k (-8.8 %). Savings confirmed after routing; v4_nh (which already carries the hacc port) stays the main line.
- 2026-11-29: v4_probe base (v4_nh, NB1) OOC: FillTask 25.2k LUT routed (~98 LUT/PE, -43 % vs v3_cs), 391 MHz. Narrow widths + hacc together are much larger after routing than HLS suggested. Waiting on v4_nh NB4 (143750) for the per-engine number with shared glue.
- 2026-11-29: v4_nh OOC (143750, NB4): 33.1k LUT/engine, 358 MHz -> ~13 engines, ~746 GCUPS (best so far, +64 % vs v3_cs). Fill is at ~98 LUT/PE (target met); 1 TCUPS at 233 MHz needs 17.4 engines = 25.3k/engine, so the remaining ~8k/engine must come from walkers (2.8k) + shared glue (~5k) + fill. Next: v4_nb8 OOC (glue amortisation), then 2 rows/PE or walker sharing.
- 2026-11-29: v3_dsp OOC (143702): 45.7k LUT/engine, 323 MHz -> ~466 GCUPS. Fill -13 % but clock -9 % (net ~+2 % vs v3_cs, below v3_hacc's +16 %). Not merged into the v4 line: v4_nh's stage-2 subtracts are already narrow (3-5 b), so the DSP packing gains little there. Step 3 decision: hacc merged (v4_nh), dsp not.
- 2026-11-29: probes so far (routed, fill 25.2k base): column-carry max ~4.6k (18/PE), s' path ~3.9k (15/PE); notb pending. Lever: v4_sp = v4_nh + s'' folded into the precompute (sT + max removed); csim 143816, cosim 143817, OOC NB1 143818 (compare to probe base), hlsdiag 143819.
- 2026-11-29: probe notb: pointers ~2.7k. Fill 25.2k = carry 4.6k + s' 3.9k + pointers 2.7k + core cell ~14k. v4_sp cosim PASS.
- 2026-11-29: v4_fix OOC NB4 (143735): 44.4k LUT/engine, 372 MHz, ~536 GCUPS; FillTask 36.6k routed (-17 % vs v3_cs). Compile-time scoring alone is worth -17 % fill after routing.
- 2026-11-29: v4_sp (s'' fold) csim/cosim PASS but routed fill only -0.6 % (Vivado already folded the constant max). Not kept. The s' cost lives in stage 1's 3-way max against s'.
- 2026-11-29: v4_nb8 (v4_fix, NB8) OOC 143736: 43.4k LUT/engine (NB4 44.4k: only -1k/engine) but 270 MHz (route-dominated -1.10 ns: fill qleft -> CU-level qws FIFO CE across 8 engines) -> ~433 GCUPS. NB8 amortisation is small and costs clock without per-SLR floorplanning. In NB8 / v4_nh NB4 util_hier the fill->walker words FIFOs (259 b x 8 LUTRAM) are ~790 LUT each = ~1.6k LUT/engine -> v4_fifo (bind to SRL): csim 143864, cosim 143865, OOC NB1 143863.
- 2026-11-30: v4_fifo (words FIFO impl=srl) csim/cosim PASS but no LUT saving (860 vs ~830 per FIFO) and 352 vs 391 MHz at NB1. Not kept.
- 2026-11-30: lever 6 (host): run_perf.sh headline tput now uses KB=3125 pairs per call per engine (was 1250), i.e. 2.5x fewer calls, so per-call start/drain gaps are amortised 2.5x further (plan: efficiency 0.963 -> ~0.98). Host already keeps 8 runs in flight per CU (evloop) and the fill is a free-running hls::task, so launch latency is already hidden; only measurable on the card. Parallel track started: H path on DSP48E2 (e = cm - H relative carry, then SIMD lanes).
- 2026-11-30: clock-vs-engines check: v4_nh NB4 OOC at a relaxed 4.0 ns (250 MHz) target, to measure how much LUT/engine drops when timing is easy (out/ooc/swg_v4_nh_nb4_v4.0).
- 2026-11-30: v4_nh NB8 OOC done: 32.1k LUT/engine, 287 MHz -> ~597 GCUPS (NB4 746) -> not kept. v4_ec (DSP-track agent) kept: NB1 fill -3.1 %, 399 MHz; merged to main. v4_dsph OOC NB1 running.

- 2026-11-30: v4_fo OOC NB4: 33.1k LUT/engine, 381 MHz -> ~794 GCUPS (+6.4 % over v4_nh) -> kept, new best. Next: v4_ecfo = v4_ec + the v4_fo store.
- 2026-11-30: v4_ecfo (v4_ec + v4_fo registered store) csim PASS (46), cosim PASS; OOC NB4 143980 queued.
- 2026-11-30: v4_dsph OOC NB1: fill 18.6k LUT (-24 % vs v4_ec), 128 DSP/engine, 394 MHz -> ~820 GCUPS on the NB1 basis -> kept. Est. NB4 ~26.5k LUT/engine (~16.6 engines); with v4_fo clock ~1.0 TCUPS. Next: v4_dsph NB4 OOC + v4_dsfo.
- 2026-11-30: relaxed-clock check done (v4_nh NB4 at 4.0 ns, 143882): 33.0k LUT/engine vs 33.1k at 2.6 ns (-0.3 %), Fmax 263 MHz. A slower clock buys no area -> "lower clock, more CUs" confirmed not worth it; stay at the 2.6 ns target.
- 2026-11-30: v4_dsfo csim PASS (46), cosim PASS; OOC NB4 144021 running (v4_dsph NB4 144018 alongside).
- 2026-11-30: v4_ec NB4 31.9k LUT/engine @ 357 MHz (~744); v4_ecfo 32.1k @ 361 MHz (~752). v4_fo's +23 MHz did not repeat on v4_ec -> NB4 clock now limited by FillTask control (p_vld/a_more, a_qleft) and walker w_len; treat ~360-380 MHz as the NB4 band. v4_dsph / v4_dsfo NB4 still running.
- 2026-11-30: v4_dsfo OOC NB4: 26.85k LUT/engine (-19 % vs v4_fo), 342 MHz -> ~16 engines, ~876 GCUPS -> new best. Clock limited by query-staging shift enable (a_qfull -> st_qb). Next: v4_qr registers that select.
- 2026-11-30: v4_dsph OOC NB4: 26.72k LUT/engine, 363 MHz -> ~16 engines, **~931 GCUPS, new best** (v4_dsfo 876: the fo store is placement noise here, ~±5 %). 1 TCUPS needs 25.6k LUT/engine at this clock (-4 %). Second DSP lever (v4_ds2, agent) and v4_qr OOC running.
- 2026-11-30: v4_ds2 (second DSP lever, stage-2 subtractions) not kept: NB1 CU +15 %, the 4-bit adds were cheap in fabric. DSP lanes pay only for >= ~8-bit adds on plain registers. Next: v4_ax (m_axi adapters ~4.9k LUT per CU, oversized for ~1-2 % bandwidth).
- 2026-11-30: v4_qr OOC NB4: 26.53k LUT/engine, 372 MHz -> ~953 GCUPS, new best (staging shift path gone). Chip build of v4_dsph (931, user request) queued as 144331 with automatic U50 run (run/card_run.sh). Next: v4_dqr (qr change on v4_dsph).
- 2026-11-30: 2-row PEs (v4_2r) estimated and stopped before implementation (designs/swg_v4_2r/NOTES.md): only ~0.5-0.75k LUT/engine shareable (2.7-4 % of fill; the shared per-PE parts are FF shift registers, not LUT), while the cell path ~1.8-2x and the DSP carry pairing breaks. Not pursued. Side lever: deskew SRL depth (~0.45k, ~2 %).
- 2026-11-30: v4_ax OOC NB4: 26.73k LUT/engine (no change: m_axi outstanding/burst pragmas leave adapter size as is), 367 MHz, ~941 GCUPS (noise) -> not kept. v4_qr chip build 144431 running on node07.
- 2026-11-30: host --kb-balance (opt-in, KBBAL=1 in run_perf.sh / card_run.sh): keeps the round count, shrinks kb so every CU gets equal calls (e.g. 50,001 hw batches: 17 calls -> 20 x kb 2,501). Headline N=200000 (16 calls / 4 CUs) unchanged.
- 2026-11-30: RapidWright test 144367 cancelled: on node05 the DCP->readable-EDIF Vivado call died (libtinfo.so.5 missing) and RapidWright hung 2.5 h. rw.sh now excludes node01/04/05/08; chip builds write routed.edf next to the DCP, so no conversion is needed there.
- 2026-11-30: v4_dqr OOC NB4: 26.65k LUT/engine, 376 MHz, ~964 GCUPS: tie with v4_qr (+1 %, noise). v4_qr chip build continues. 1 TCUPS still needs ~-4 % LUT/engine or ~+4 % clock.
- 2026-11-30: chip build 144431 (v4_qr, Vitis 2025.1) FAILED at link: Vivado 2025.1 cannot decrypt the U50 202210 platform's clk_metadata_adapter IP (2019.1 envelope; 'Error generated from encrypted envelope'). Not licence (server reachable, Synthesis licence granted). Standalone synth of that file: 2025.1 fails, 2022.2 and 2023.1 SYNTH_OK. 2022.2 v++ refuses a 2025.1 .xo. -> slurm/build.sh VITIS_SETTINGS / XO; chip build rerun end-to-end on Vitis 2023.1 (144659, build swg_v4_qr_pe256_nb4_nk4_L256_v231, pipeline -> RapidWright -> U50). OOC numbers are 2025.1; the 2023.1 HLS/impl QoR may differ.
- 2026-12-01: chip build 144659 (v4_qr, Vitis 2023.1) passed HLS (all loops II=1, 3.9 h) but impl DRC failed: RAMB36 over-utilised in pblock_dynamic_SLR0 (560 needed, 552 sites). Per CU 272 RAMB36 = 4 x 64 pointer store + 16 in the 512-bit m_axi read buffers (width-bound: v4_ax's depth pragmas could not shrink them); 2 CUs pinned per SLR. Fix: tcl/hls_pre_chip.tcl (config_interface -m_axi_buffer_impl uram, design uses no URAM) via build.sh HLS_PRE_TCL -> 256 RAMB36/CU, SLR0 528/552. Rebuild 145320 (swg_v4_qr_pe256_nb4_nk4_L256_v231u). Note: BRAM caps engines at ~18 on U50 (pointer stores 64 RAMB36/engine); > 16 engines needs pointer stores in URAM.
- 2026-12-01: 2025.1 link failure root cause: every 2025.1 IP is encrypted with key "xilinxt_2025.1-2029.x" (2023.1: "xilinxt_2022_10"); the U50 platform's single encrypted IP file, clk_metadata_adapter_v1_0 (ulp clock adapters), uses "xilinxt_2019_02", which 2025.1 no longer has. 2023.1 synth of it: 0 cells, clk_out = clk_in net (diag 145358); the same xsa carries AMD's plain-text copy (other_ipdefs: assign clk_out=clk_in). tools/make_u50_platform_2025.sh makes platforms/<same name> with that file swapped in (same shell/name). build.sh default back to 2025.1 + patched platform (VITIS_SETTINGS=<2023.1> still possible). Jobs: link test with the old 2025.1 XO 145359 (checks synth gets past the adapter; impl will hit the old BRAM DRC), full 2025.1 v4_qr build with m_axi URAM 145360 (swg_v4_qr_pe256_nb4_nk4_L256_v251u) -> RapidWright -> U50. 2023.1 fallback 145320 held.
- 2026-12-01: link test 145359 (2025.1 + patched platform): vpl synth Completed (02:41 -> 05:19), all clk_metadata_adapter runs OK -> 2025.1 links the U50 platform. Cancelled at impl (old XO would only hit the known BRAM DRC); 2023.1 fallback 145320 cancelled. Full 2025.1 build 145360 continues.
- 2026-12-01: **FIRST ON-DEVICE RESULT.** v4_qr chip build 145360 (Vitis 2025.1, patched platform, m_axi in URAM): BUILD_DONE dist/swg_v4_qr_pe256_nb4_nk4_L256_v251u.tar.gz; 16 engines; kernel clock auto-scaled 300 -> **237.3 MHz** (projection 0.65 x 372 = 242). U50 0000:02:00.1 on node08: tput (200k full 256x256 pairs, kb 3125, 11 reps) **944.6 GCUPS kernel (14.41 M aln/s), EXACT (0 mismatches, 0 drops)**, e2e 380 GCUPS; correct_mix/adv/edge/affedge all EXACT. Projection was ~953 (-0.9 %). Chip worst path: words FIFO full_n -> FillTask state (-0.881 ns @ 300). RapidWright (145478): fill engines spread over up to 13 clock regions (box up to 620 cols); top nets WalkTask w_phase fanout 1007, FillTask in_tok replica 4.5k PIPs. Next: 1 TCUPS needs ~251 MHz at 16 engines (+6 %): register the words-FIFO full_n into fill, w_phase replication, per-engine pblocks (out/rw/.../rw_pblocks.tcl).
- 2026-12-01: **target raised to 2 TCUPS** (user). designs/PLAN_2TCUPS.md: needs ~-30-40 % LUT/engine AND +10-25 % chip clock; >18 engines also needs the pointer store below 64 RAMB36/engine. First iteration C1: per-CU pblocks (tcl/floorplan_cu.tcl), dry run on the routed v4_qr DCP (145558), then a relink of the v4_qr XO.
- 2026-12-01: M1 probe (NSLOT 4 -> 2, csim cycle model 145560): exact but +13-26 % rounds (fill waits on walkers) -> not kept; >18 engines will need the store in URAM (M2).
- 2026-12-01: C1 floorplan: per-CU pblocks (tcl/floorplan_cu.tcl) applied cleanly to the routed v4_qr DCP (dry run 145561). Relink of the v4_qr XO with FLOORPLAN=cu (CUs 3/4 on HBM ports 16-21) = build 145562 (swg_v4_qr_pe256_nb4_nk4_L256_fpcu), pipeline RapidWright + card run. Baseline: 237.3 MHz.

# NOVELTY — what is new here, and how the best designs compare

Status 2026-10-15. Sources: notes/novelty/LIT_REVIEW.md (literature and code search, citations),
notes/novelty/BEST_DESIGNS.md (every number cited to its result JSON), notes/audit/AUDIT_2026-10-15.md.
All chip numbers below use the single-thread event-loop host, measured back to back (global linear: notes/fast/HW_RESULTS.md §6).
Column A is stock DP-HLS (per-PE banks, no cuts) built at chip level and measured with the same host and protocol
(notes/fast/HW_RESULTS.md §7, notes/lp_affine/CHIP_RESULTS.md §6). Both are BRAM-bound: 2 blocks (linear), 1 block (affine).

"Not found" below means the search found no prior use, not proof that none exists.

## 1. Optimizations and their novelty

| # | Optimization | Verdict | Closest prior art | What is ours |
|---|---|---|---|---|
| 1 | **r3**: radix-3 packing of traceback pointers (5 cells per byte, 1.6 b/cell) into wide URAM words, decoder inside the traceback loop | **Novel combination** | Trit packing is textbook and used for ternary neural nets (llama.cpp TQ1_0, TENET arXiv 2509.13765). Aligners that cut traceback bits (Lin 2019, Chi 2022, Wu ISCAS 2021) use binary codes | No aligner on any platform found storing traceback pointers in base 3. The URAM column quantisation (205-bit r3 word = 3 columns vs 256-bit bin = 4) is what turns 20 % fewer bits into 33 % more blocks |
| 2 | **Liveness pruning (LP)** (no longer pays at L2048 once the cuts and flag relocation exist: r3 + LP + cuts 22,803 < r3-reloc 24,518; keep for L ≥ 4096 or combined with reloc): store only pointers a global traceback can reach (presence bitmap + live r3 bytes), host CPU recompute on overflow, overlapped with the card | **Novel combination** (measured gain at L2048 now superseded by flag relocation) | Dead back-pointer deletion in on-line Viterbi (Šrámek et al. WABI 2007; Jung ICASSP 1996); TALCO (HPCA 2024) convergence + host fallback, no pruning within a tile; Scrooge DENT fixed-window discard | Data-dependent pruning of a filled tile's pointers in an accelerator, combined with r3 and an overlapped bit-exact fallback |
| 2b | **Affine flag relocation with an exactness condition** (6 codes: trit + bit; built and measured, best affine design) | **Novel combination** | Flag placement as in Wu et al. ISCAS 2021 | New: the exactness condition (mismatch > 2·open and extend ≤ 0, proved; the host refuses other scorings) and r3 + relocation. Also new: Wu21's encoding is **not** bit-exact under DP-HLS rules (two-piece asm5: 11 % of natural pairs diverge; notes/review/IMPROVEMENTS_ENC.md) |
| 3 | **Two-piece pointer analysis**: 39 of 80 states reachable (lemmas), separable (sep) layout with r3 trits, r39 packing | **Partially novel** | Wu et al. ISCAS 2021 (ASIC, RTL public): about 21 codes, denser than our 39 states, by storing gap flags only on diagonal-source cells | Lemmas, exhaustive reachable set, radix packing on FPGA, bit-exact vs DP-HLS. Combining our lemma with Wu's flag placement might reach about 14 codes (untested, see LIT_REVIEW) |
| 4 | **Combination: r3 + LP + TB_II=2 + cycle cuts** in one DP-HLS kernel | **Novel combination** | None found | The combined designs in §2 column D |
| 5 | Local alignment without a stop pointer (origin tracked), so r3 applies to SW | Weak novel combination | Start-point tracking in software (SIM, SSW reverse pass) | Dropping END to fit 3 states |
| 6 | **bin**: merging per-PE pointer banks into one wide word per wavefront | **Known** | Wu 2021 RTL (16 PEs × 5 b in one word), WFA-FPGA, HLS `array_reshape` | New relative to DP-HLS/GACT/TALCO; the measured U50 effect (−30 % LUT, 2 → 14 blocks at L2048) |
| 7 | Fixed-cycle cuts (FAST_INIT/CHUNK/IO/TBOUT/INST) | Known engineering | AMD UG1399 | Measured −24 % cycles in DP-HLS |
| 8 | TB_II=2, then TB_II=3 + FAST_TBOUT=3 (2026-11-04) | Known technique | II-for-clock trade | Observation: at ≥93 % URAM fill the traceback recurrence sets the clock; the single-block discriminator (196 MHz) showed the 20-block loss is placement, and TB_II=3 with a registered URAM output plus in-loop path packing recovers 146 → 176 MHz |
| 9 | Event-loop host (one thread, non-blocking polling) | Known engineering | XRT practice | Measured: per-CU-thread host loses 4–9 %, more with more CUs |
| 10 | 1-bit plane at degenerate scoring, non-power-of-two N_B padding, Vivado strategies | Known | LCS; UG1399; standard | Measurements only |
| — | Stock DP-HLS fixes (two-piece uninitialised state, HLS stall) | Bug fixes | — | Upstreamable |

## 2. Best designs per algorithm (U50, 2,048 × 2,048 full-matrix tiles, bit-exact, sustained aln/s)

### 2.0 Current best, 2026-10-19 (event-loop host, same protocol; notes/review/NEW_RESULTS_2026-10-19.md)

GCUPS = aln/s × 2048² / 10⁹ (full matrix). "cuts" = fixed-cycle cuts, "II2" = TB_II=2, "reloc" = affine flag
relocation (6 codes; bin arm 3 raw bits), "trim" = 9th URAM row removed (TB_TRIM).

| Algorithm | Stock DP-HLS | Best without r3 | Best with r3 | r3 vs without | r3 vs stock |
|---|---|---|---|---|---|
| Global linear (NW) | 4,476 (18.8 GCUPS) | 101,929: bin 12 blocks, difference PE + 2 cells/PE (FAST_DIFF + FAST_WF2) + cuts + TBOUT=3 + TB_II=3, 249 MHz; 427.5 GCUPS, 5,148 aln/J (2026-11-08) | **445,212** (2026-11-30: the 436,134 headline .xo relinked with post-route phys_opt — 245.2 MHz stamp / **245 on the card** vs 240 — **1,867.4 GCUPS**, exact on full / mix / edge, every-pass 0 bad); before: **436,134** (2026-11-23): same design + **DEC3** decider (counter instead of wide compares, registered ring insert, narrow state; decider 13.2k → 6.4k LUT/block) + whole-CU pblock excluding the SLR0 corner strip X6Y0:X7Y0, **243.1 MHz**, **1,829.3 GCUPS**, exact on full/mix/edge; 60 s sustained 436,223 aln/s at 34.3 W → 12,704 aln/J; previously **363,895**: r3 **20 blocks of 256 PEs × 2 cells** (PE256 × C2 diagonal; per-column URAM write enables in the chasing store, CHASE_COLWE, keep TB_TRIM at 24 URAM/block), one-port streaming traceback (compact decider) + many batches per kernel call + chasing store, **203.9 MHz**; **1,526.3 GCUPS**, 11,064 aln/J at 32.9 W (2026-11-15; exact on full/mix/edge; run-time scoring). Previous: 304,164 with PE128 × 4 cells at 156 MHz (1,275.8 GCUPS). 20 blocks fit only with r3 (bin at 4 cells needs 30 URAM/block → 16) | **+257 %** vs bin as built (bin lacks TBWIN, KB, multi-cell PEs and chasing; same-design ratio ≈ +22 % at 2 cells; only r3 reaches 20 blocks) | 97.4× |
| Semi-global linear | 4,303 (18.0) | 145,495: bin 12 blocks, same headline stack (difference PE + 2 cells/PE + streaming TB + batching + SG_MAX1), 271 MHz; 610.3 GCUPS, 6,263 aln/J (2026-11-11) | **418,867** (2026-11-30: same netlist relinked with post-route phys_opt, 225.1 MHz stamp / 225 card, **1,756.9 GCUPS**, exact, every-pass 0 bad, 11,906 aln/J at 35.2 W); before: **400,795**: r3 20 blocks PE256 × C2 on the NW-long DEC3 stack (DEC3 decider, chasing store, whole-CU no-attic pblock) + SG_TAP delay-line last-row tap, 219.7 MHz; **1,681.1 GCUPS**, 11,713 aln/J at 34.2 W (2026-11-27; exact on map/sgtie/sgedge/mix/full, every-pass check 11/11; previous 238,373 / 999.8 GCUPS, r3 16 blocks PE128 × C4 at 153.5 MHz) | +175 % vs bin as built (bin 12 blocks; r3 is what lets 20 PE256 blocks fit) | 93.1× |
| Global affine (Gotoh) | 1,598 (6.7) | 32,941: bin 10 blocks, difference PE + relocation + cuts, 142 MHz; 138.2 GCUPS, 1,324 aln/J (2026-11-11) | **161,340** (2026-12-01: the same .xo relinked with post-route phys_opt, 245.1 MHz stamp / 245 card vs 240; **676.7 GCUPS**, exact on all 9 card sets, every-pass 0 bad, 3,266 aln/J at 49.4 W); before: **157,944**: r3 12 blocks (NB2×NK6) of 256 PEs + chasing store + banked sidecar + **merged strips** (GA_MERGED_STRIPS + GA_MS_DCINIT + GA_MS_OREG, dphls_ga_ms2_s2; −8.9 % cycles: 18,341 /aln/block), 241.4 MHz; **662.5 GCUPS**, 3,248 aln/J at 48.6 W (2026-11-29; exact on all sets at 2/−3/−2/−1 and 3/−1/−1/−1, every-pass 0 bad). Before: **140,514**: r3 12 blocks (NB2×NK6) of 256 PEs + **chasing store (global branch) + banked sidecar (CLK_XBANK) + XLAT3 / COLPRED / FINEARLY** (dphls_ga_clk), 235.6 MHz; **589.4 GCUPS**, 3,106 aln/J at 45.2 W (2026-11-29; exact on mix/affedge/edge/full at 2/−3/−2/−1 and 3/−1/−1/−1, every-pass 0 bad; with CELLF as well: 208.1 MHz, 122,617). Before: **121,287**: r3 12 blocks (NB2×NK6) of **256 PEs** with a split traceback store (648 b URAM + 24 b BRAM sidecar per word, TB_XBITS), difference PE + relocation + batching + lean streaming traceback (ATBWIN_FLAT2 + OUTREG), 230 MHz; **508.7 GCUPS**, 2,901 aln/J at 41.8 W, 121,233 sustained 60 s (2026-11-15; exact on mix/affedge/edge/full at 2/−3/−2/−1 and 3/−1/−1/−1; PE128 FLAT2 + OUTREG 77,859 at 259 MHz; 70,288 with the first flat decider at 230.5 MHz; 36,346 with cuts at 133 MHz; admits \|extend\| ≤ \|open\| — the minimap2 2/−4/−4/−2 scoring needs the older 24,518 build) | +268 % vs bin as built (bin is the older cuts design; same-design ratio was +10.3 %, 12 vs 10 blocks) | 75.9× |
| Local affine = Smith-Waterman-Gotoh (with host trim, see note) | 1,605 (6.7) | **106,898** @ 2/−3/−2/−1 (default), **109,653** @ 2/−3/−2/−2 (**459.9 GCUPS**; 2026-11-30, clock round dphls_swg_ms_clk, 240.6 MHz stamp / 240 card, exact on all card sets, every-pass 0 bad, 2,412 aln/J at 44.3 W; was 104,767 / 107,420 = 450.6), 103,561 @ 3/−1/−1/−1 (base): bin 8 blocks × PE256 + chasing store + banked sidecar + flat fill cell + **merged strips** (SWG_MERGED_STRIPS, dphls_swg_ms; heads of strips relocated in the store and remapped by the traceback owner), LINK_SLR 2 + 2, **238.1 MHz**, 2,451 aln/J at 42.6 W, exact on all card sets, every-pass 0 bad (2026-11-28). Before: 93,671 / 95,763 (401.7 GCUPS) without merged strips, 236.7 MHz, 2,328 aln/J (2026-11-28). The 12 × PE128 layout is URAM-bound (544/640); wide blocks trade URAM for LUT. Before: 85,601 @default / 86,302 @2/−3/−2/−2 (362.0 GCUPS), 12 × PE128 at 264.1 MHz, 2,093 aln/J at 40.9 W (2026-11-27; XBANK alone 258.3 MHz, 84,628). Before that: 75,766 @default / 76,374 @2/−3/−2/−2 (320.3 GCUPS) with the chasing store alone, 234.4 MHz, 2,123 aln/J at 35.7 W (2026-11-18). Before that: 67,613 @default with a split traceback store (360 b URAM + 24 b BRAM sidecar, TB_XBITS) + lean3 cuts (tracker reuse, fused clamp, 14-bit H), difference PE + relocation + batching + lean streaming traceback (FLAT2 + OUTREG), 220 MHz; **283.6 GCUPS** (2026-11-15; exact on mix/sw/adv/affedge/edge/full; 10-block FLAT2 57,004 at 224 MHz); 64,540 @ 2/−3/−2/−2, 70,862 @ 3/−1/−1/−1 | **70,873** @ 2/−3/−2/−2: r3 12 blocks, same design (FLAT2 + OUTREG), 222.4 MHz; **297.3 GCUPS**, 2,055 aln/J at 34.5 W, 66,806 end-to-end (2026-11-14; was 66,063 at 207 MHz). r3+reloc admitted only for mismatch > 2·extend | same design (FLAT2): **+18.2 %** @2/−3/−2/−2 (70,873 vs 59,955; 12 vs 10 blocks), +19.3 % @3/−1/−1/−1 (67,332 vs 56,439); at 2/−3/−2/−1 only bin (r3 can't relocate) | 44.2× |
| Global linear **fixed scoring** (separate row; scoring 2/−3/−1 compiled into the bitstream, one bitstream per scoring — not the headline) | – | – | **361,930**: chase3 headline with a constant-table cell (dphls_chase3_const), r3 20 blocks, 185.3 MHz (vs 156.4 run-time); **1,518 GCUPS**, 12,071 aln/J at 30.0 W (2026-11-15; exact on full/mix/edge; same cycles, −11.7 % LUT/CU) | +19.0 % vs the PE128 × C4 run-time design (clock only); the PE256 × C2 run-time headline (363,895) now matches it | – |
| Local affine = SWG **256 bp (short reads)** | – | **9.03M** = **591.8 GCUPS** (2026-11-30, same .xo relinked: kernel clock timed at 3.0 ns + post-route phys_opt → 298.3 MHz stamp / 295 card; exact on all 16 sets at 3 scorings, every-pass 0 bad, 565.9 at 256, 153,284 aln/J at 56.3 W); before: **8.89M** = **582.5 GCUPS** (2026-11-30): dphls_swg_pe_s3 (pes7b: the 2026-11-29 lean cell + the NW-short I/O fixes ported — merge task, wide AxiW, FSM tie, walker staging / no-reset / look-ahead — and new fill cuts (negated-score registers, match look-ahead, token reset, pre-shifted reference word); -DSWGS_FILL_ARM0=0 keeps the fill loop at depth 3 — depth 2 made the stage-1 enable a BUFGCE net and fell to 247.2 MHz), 8 engines × 256 PEs, **294.1 MHz**, exact on all 16 card sets at 3 scorings, every-pass parsed check 0 bad (11 reps), 553.2 GCUPS at 256 pairs/call; at BWA-MEM 1/−4/−6/−1: 8.90M = 583.3 GCUPS, exact (mix, adv, full; every-pass 0 bad), sustained 8.44M aln/s at 55.1 W = 153,127 aln/J. Before: 8.58M = 562.6 GCUPS (2026-11-29): dphls_swg_pe_s with -DAW=5 -DSWGS_W=5 (PE_NOSHADOW + PE_FCLAMP + PE_HGATE on the C-slow free-running engine), 8 engines × 256 PEs, 280.3 MHz, exact on all card sets at 3 scorings, every-pass 0 bad, 147,659 aln/J at 55.4 W; at BWA-MEM 1/−4/−6/−1: 8.59M = 563.0, exact. Before: 7.98M = 523.0 GCUPS (2026-11-20): dphls_swg_short3cs_a, 8 engines × 256 PEs, 264.0 MHz, free-running fill + walker (hls::task, no stall-enable net), C-slow cell (cell split in 2 stages, 2 interleaved pair streams per engine), sticky drop flag checked on the card; 499.2 GCUPS at 256 pairs/call; 136,188 aln/J at 56.0 W; exact on 17/17 card runs at three scorings, no drop flag. Previous **5.71M**: bin, short-tile engine (dphls_swg_short): 8 engines × 256 PEs (NB2×NK4), affine difference cell with a per-PE max tracker + 256:1 scanner, 2 windowed local walkers per engine, run-time scoring, fill state kept inside the loop (no 14k-fanout loop-exit copies), **185.9 MHz** (SSI_SpreadLogic_high; default placement 180.5); **374.0 GCUPS** kernel with 1,250 pairs per batch (359.9 at 256) (2026-11-16; exact on 16/16 sets at three scorings; 136,611 aln/J at 40.2 W; default-placement twin 180.5 MHz, 5.55M, exact; first build 5.09M / 333.8 GCUPS at 168.2 MHz, 126,352 aln/J at 38.9 W, 2026-11-16; exact on mix/full/edge/sw/adv/affedge/pbsim at 2/−3/−2/−1 and on mix/adv/full at 2/−3/−2/−2 and 3/−1/−1/−1) | r3 not built (memory does not bind at 256 bp) | n/a | – |
| Local affine = SWG 256 bp, **fixed scoring 2/−3/−2/−1** (separate table; one bitstream per scoring) | – | **16.08M** = **1,053.7 GCUPS** (2026-12-04, same ckp .xo relinked with ExtraNetDelay_high placement, 265 MHz card, exact, every-pass 0/22, 285,068 aln/J); before: **15.81M** = **1,035.8 GCUPS** (2026-12-03, swg_v4_ckp clock round: FIFO credits + registered store-read packet on the DSP carry cell, 16 engines, 260 MHz card, exact on 5 card sets, every-pass 0/22); before: 956.1 (240 card); before: 944.6 (2026-12-01, 235 card, no every-pass check); before: **12.69M** = **831.6 GCUPS** (2026-11-30): the SWG research archive's swg_v4_nh cell (compile-time scoring, narrow fields, H in the column carry) on our short engine, 12 engines × 256 PEs, 290.2 MHz, exact on all card sets, every-pass 0 bad, 231,632 aln/J at 54.2 W; +42.8 % vs the run-time cell (582.5) | – | – | – |
| Local affine = SWG 256 bp, **fixed scoring BWA-MEM 1/−4/−6/−1** (separate table) | – | **15.45M** = **1,012.8 GCUPS** (2026-12-04, swg_v4_ckp at BWA-MEM compiled in, 16 engines, 255 MHz card, exact on 5 card sets, every-pass 0/22, 331,648 aln/J); before: **11.06M** = **725.1 GCUPS** (2026-12-01): dphls_swg_fix at BWA-MEM scoring, 10 engines (NB2 × NK5), 290 MHz card, exact on all 10 card sets, every-pass 0 bad, 243,521 aln/J at 43.0 W; +24.3 % vs the run-time cell at BWA-MEM (583.3) | – | – | – |
| Local affine = SWG 2048 bp, **fixed scoring 2/−3/−2/−1** (separate table) | – | **109,269** = **458.3 GCUPS** (2026-11-30): dphls_swg_ms_fix (compile-time scoring on the merged-strips SWG-long design, CU −25 % LUT), 8 × PE256, 245 MHz card, exact, every-pass 0 bad, 3,200 aln/J at 34.1 W; +2.2 % aln/s and +33 % aln/J vs the run-time cell at the same scoring | – | – | – |
| SWG **score-only** (no traceback; separate row — score + end coordinates only) | – | – | **111,131** @ all three scorings: 20 blocks, affine difference cell (swg_diff) + narrow trackers + KB, 202 MHz; **466.1 GCUPS**, 2,931 aln/J at 37.9 W (2026-11-12) | n/a (no traceback store, packing irrelevant) | – |
| Two-piece affine | does not build as published | 10,725: bin 4, cuts; 45.0 GCUPS, 564 aln/J | **13,710**: sep 5, cuts + II2, 119 MHz; **57.5 GCUPS**, 653 aln/J | **+15 … +28 %** (point +27.8 %; seed-sensitive, bin + cuts + II2 not built) | – |
| Smith-Waterman (local linear) | not built | **39,282**: bin + END 12, cuts; 164.8 GCUPS | 31,689: r3 + origin 10, cuts; 132.9 GCUPS | **−19 %** (LUT-bound) | – |
| Global linear 256 bp (short reads) | 846,549 (old host) | **45.29M** = **2,968.1 GCUPS** (2026-11-30): dphls_short4_clk, **40 engines (NB8 × NK5, link-only from the 32-engine .xo)**, 300 MHz (routed WNS 0.000), exact on all card sets, every-pass parsed 0 bad (11 reps), KB 2,500 balanced 45.13M, sustained 42.21M aln/s at 45.2 W = 934,401 aln/J; was **36.42M** = **2,386.9 GCUPS** (2026-11-29): dphls_short4_clk (all clock defines), 32 engines, 300 MHz, exact on all card sets, every-pass 0 bad, 882,170 aln/J at 38.8 W; was **30.50M** = **1,998.6 GCUPS** (2026-11-21): dphls_short4, 32 engines (NB8×NK4), 253.3 MHz, free-running fill + walker, loop state in struct, drop flag; host `--kb-balance`, effective 3,125 pairs/call (the 19.26M at KB 5000 was 5 calls on 4 CUs); 30.27M at 1,250 pairs/call, 28.63M = 1,876.5 at 256; 807,408 aln/J at 35.4 W; exact on 9/9 card runs, no drop flag. 40 engines of this design fail routing (attic congestion). Previous **29.33M**: bin, new short-tile engine (dphls_short): 40 engines × 256 PEs, query resident, pairs streamed back to back, 2 windowed walkers per engine, run-time scoring, 195.9 MHz; **1,922.5 GCUPS** kernel with 5,000 pairs per batch (2026-11-15; 1,809.5 at 256 per batch), 789,924 aln/J at 34.9 W (2026-11-15; exact on full 200k / mix / edge). End-to-end 7.22M aln/s (473 GCUPS) is host/PCIe-bound. Valid scorings: max(match, mismatch) − 2·gap ≤ 7 (host does not check yet). Previous: 3.16M (207.3 GCUPS) | 3.16M: r3 48, cuts + multi-batch, 162 MHz; 207.3 GCUPS (r3 not built for the new engine) | n/a (memory does not bind at 256 bp) | 32.6× |
| Banded two-piece BW500 L2048 | 2,370 (1 block) | **14,585**: bin 7 (77 MHz, 521k LUT) | sep 7 failed routing; LUT-bound at every minimap2 band ≤ 500 | r3 buys nothing | – |

Notes on the 2026-10-19 results:
- **Clock and PE work, 2026-11-03 … 11-08 (notes/plan_runs/F.md; INTERMEDIATE_REPORT.md §7):** TBOUT=3 + TB_II=3
  (traceback output and URAM latency), FAST_COLSEL (index-free wavefront loop: all worst paths started at the loop
  index), FAST_DIFF (difference-recurrence PE: 3-bit differences instead of 16-bit scores, exact, −61 % LUT) and
  FAST_WF2 (two cells per PE per cycle). Global linear r3: 67,915 → 76,615 → 90,323 → 97,830 (1 cell) → **124,361**
  (2 cells, 16 blocks). Fair comparison: with one cell per PE and every clock fix bin clocks much higher (258 vs
  213 MHz with COLSEL), so r3 leads by only +3.2 % (COLSEL) / +11.7 % (best vs best); with two cells per PE memory
  binds again (bin 40 URAM/block → 12 blocks, r3 30 → 16) and r3 leads by +22.0 %. Other algorithms: only
  semi-global has the new clock fixes so far.
- **Fmax phase (2026-11-03/04, notes/plan_runs/F.md):** a single r3 block closes at 196 MHz, so the 20-block 146 MHz
  was placement/congestion. FAST_TBOUT=3 (path packed inside the TB loop) removes the 64-bank output buffer and its
  long nets (r3 152 MHz, 70,187); TB_II=3 then registers the URAM output of the TB recurrence: r3 176 MHz, 76,615
  aln/s (+12.8 %), at 2.6k more cycles per call. bin is PE-chain-bound (19 of 20 worst paths), so it gets TBOUT=3
  only: 169 MHz, 61,742. TB_II=3 would only add cycles for bin. Not yet re-applied to the other algorithms.
- **256 bp update (2026-11-02, notes/plan_runs/P1.md):** running K = 64 batches per kernel call (FAST_KB) removes the
  per-call launch floor; 48 blocks (NB8 × NK6) route at 161–162 MHz; bin and r3 both give 3.16M aln/s, 0 mismatches.
  64 blocks fail routing. Double buffering (FAST_DBUF) is 1.65× per block but +48 % LUT: 16 blocks 1.92M, 32 blocks
  123 MHz → 2.64M, below 48 blocks without it. r3 has no advantage at 256 bp.
- **Removing the half-empty 9th URAM row (trim) helps bin, not r3:** bin 14 → 16 blocks (+3.9 %), r3 unchanged
  (67,582 trimmed vs 67,915). It narrows the global-linear lead from +21.6 % to +17.1 %; aln/J lead from +31 % to +12 %.
- **Affine flag relocation works** (bit-exact; host refuses scorings outside mismatch > 2·open, extend ≤ 0): r3-reloc 12
  blocks is the best affine design. It was built without the cycle cuts; reloc + cuts is not built yet. With cuts but no
  reloc, r3 8 + II2 gives 23,476 vs bin 7 + II2 20,534 (+14.3 %). Liveness pruning no longer pays (r3 + LP + cuts 22,803).
- **Local affine: stock DP-HLS never writes its stop pointer** (`TB_PH` is dead code in kernel_local_affine.cpp), so
  its traceback runs from the max cell to row/column 0 instead of stopping at the local start. Our designs are
  bit-exact to that behaviour, so r3 needs no origin tracking here, but the output is not a locally terminated
  Smith-Waterman-Gotoh alignment. **Fixed on the host (2026-10-20):** keeping the best-scoring suffix of the path
  gives a true SWG alignment; on all 34,000 hardware outputs per build (r3 and bin) the trimmed score equals an
  independent SWG score (notes/local_affine/RESULTS.md). So +14.0 % holds for true SWG. Upstream bug to report.
- **Affine: the +10.4 % is block count only.** At equal blocks (10 vs 10, both reloc, no cuts) r3 loses: 20,534 vs
  22,206 (−7.5 %; 112 vs 120 MHz). r3-reloc wins because 45 URAM/block admits 12 blocks (NB2×NK6, 6 CUs) against
  bin-reloc's 10 (10 CUs). Above loaded idle: r3 24,518 / (23.42 − 19.33) W ≈ 6,000 aln/J vs bin 22,206 / (23.10 −
  19.58) W ≈ 6,300 aln/J, about −5 % for r3. (The two 20,534 results — bin 7 + cuts + II2 at 126 MHz and r3-reloc 10 at
  112 MHz — are a coincidence: 42,951 vs 54,538 cycles per call.)
- **Two-piece +27.8 %** compares sep with cuts + II2 against bin with cuts at II=1 (bin + II2 with cuts was not built;
  unbanded pre-cut bin lost 1–2 % from II2, so the ratio is probably close).
- **Semi-global affine:** only r3 was built (15,616 aln/s); no bin arm, so no ratio.
- **SG_MAX1** (semi-global): stock keeps 128 per-PE max trackers, but only the PE holding the last query row can ever
  update; SG_MAX1 keeps that single tracker (−34 % LUT vs upstream). Both bin and r3 builds use it; stock does not.
- **Not built yet (so "best" is current, not final):** reloc + cuts (either arm); trim on affine / two-piece (either
  arm); bin + cuts + II2 for two-piece; bin arm for semi-global affine.
- **Known broken build, excluded:** la_r3 NB2×NK4 gives mismatches on hardware (3,940 / 10,000 on mix) and 290k cycles per
  call, though csim at NB2 passed. Not debugged.
- Every chip point is one place-and-route run (±10 MHz moves ratios by roughly ±8 %).

### 2.1 Earlier table (2026-10-16, before trim / cuts on affine and two-piece)

| Algorithm | A. Public baseline (stock DP-HLS on U50) | B. Best without r3 (our other optimizations) | C. r3 only | D. r3 + all optimizations | D vs B |
|---|---|---|---|---|---|
| Global linear | 4,476: 2 blocks (BRAM-bound), 118 MHz, 284 aln/J; D = **15.2×** | 55,847: bin 14 blocks, cuts + TB_II=2, 172 MHz, 2,316 aln/J | 41,795: r3 16 blocks, pre-cut, 135 MHz (bin pre-cut 38,914) | **67,915**: r3 20 blocks, cuts + TB_II=2, 146 MHz, 3,029 aln/J | **+21.6 %** |
| Global affine | 1,598: 1 block (BRAM-bound), 85 MHz, 108 aln/J; D = **10.6×** | 14,303: bin 7 blocks, 114 MHz, 662 aln/J | 16,327: r3 8 blocks, 112 MHz, **742 aln/J** | **16,983**: r3 + LP 9 blocks, 109 MHz, 705 aln/J | **+19 %** |
| Two-piece affine | does not build as published (HLS stall, uninitialised state) | 8,255: bin 4 blocks, 113 MHz, 440 aln/J | 8,902: sep 5 blocks, 96 MHz, 458 aln/J | **9,380**: sep 5 blocks + TB_II=2, 108 MHz, **471 aln/J** | **+14 %** |
| Global linear, 256 bp | 846,549: 32 blocks (old host) | **1.68M**: bin 64 blocks, no cuts, 137 MHz, 87,443 aln/J | 946,622: r3 32 blocks (ties bin 32 within 0.02 %) | 1.03M: r3 64 blocks + cuts, 51 MHz (99 % CLB fill) | **0.62×, bin wins** |
| Smith-Waterman (local linear) | not built | **39,282**: bin + END 12 blocks + cuts, 131 MHz, 1,832 aln/J | 24,223: r3 + origin 10 blocks, no cuts, 133 MHz | 31,689: r3 + origin 10 blocks + cuts, 127 MHz, 1,532 aln/J (12 blocks fails routing) | **0.81×, bin wins** (0.89× at 10 vs 10 blocks) |

### GCUPS at chip scale (aln/s × L² / 10⁹, full matrix, sustained; GCUPS/W = aln/J × L² / 10⁹)

| Algorithm | A. stock | B. best without r3 | C. r3 only | D. r3 + all |
|---|---|---|---|---|
| Global linear 2,048 | 18.8 (1.19 /W) | 234.3 (9.71 /W) | 175.3 (8.90 /W; bin pre-cut 163.2, 7.18 /W) | **284.9 (12.70 /W)** |
| Global affine 2,048 | 6.7 (0.45 /W) | 60.0 (2.78 /W) | 68.5 (**3.11 /W**) | **71.2** (2.96 /W) |
| Two-piece 2,048 | — | 34.6 (1.85 /W) | 37.3 (1.92 /W) | **39.3 (1.97 /W)** |
| Global linear 256 | 55.5 (old host) | **207.3 (8.67 /W)** (bin 48 blocks, cuts + K=64, 2026-11-02; was 109.9, 5.73 /W) | 62.0 (3.56 /W) | 207.3 (8.51 /W) (r3 48 blocks, cuts + K=64; was 67.8) |
| Smith-Waterman 2,048 | — | **164.8 (7.69 /W)** | 101.6 (5.12 /W) | 132.9 (6.43 /W) |

- Efficiency vs peak (PE × MHz × blocks): r3 global linear 284.9 of 373.8 GCUPS (76 %), bin 234.3 of 308.2 (76 %).
  The rest is traceback and I/O time.
- Published DP-HLS figures as GCUPS (co-simulation, 256 bp, F1; not comparable): global linear 230, affine 187,
  two-piece 69.

Reading the table:
- Column C in global linear is below B because C predates the cycle cuts. The r3-only effect at equal base is +7.4 % pre-cut and +10.1 % at TB II=1 after the cuts (event-loop host).
- In affine, bin + LP was never built, so of D's +19 % about +14 % is r3 and +4 % is LP. r3 alone has the best aln/J.
- aln/J gains in global linear (+31 %) are almost all board baseline power: bin's 7-CU layout idles 2.5–3.1 W higher. Above the loaded-idle baseline r3 vs bin is +1.6 % (headline), −5.9 % (II=1), +4.5 % (pre-cut).
- Every chip point is one place-and-route run; a ±10 MHz clock swing moves the global-linear ratio to roughly +14 … +31 %.
- Where memory does not bind (256 bp), r3 buys nothing (superseded 2026-11-02: 3.16M aln/s, 207.3 GCUPS, 132,370 aln/J at 48 blocks with multi-batch calls; notes/plan_runs/P1.md); at 64 blocks with the cuts the device is 98–99.6 % full and
  the clock collapses (bin 86, r3 51 MHz).
- Smith-Waterman at PE128 is LUT/routing-bound, not URAM-bound: r3 + origin needs +21 % LUT per block, so r3 stops
  at 10 blocks (12 fails routing) and runs a lower clock. r3's URAM saving does not turn into blocks there
  (notes/local/CHIP_RESULTS.md).

## 3. Against published designs

No published design matches this setting (U50, 2048² full matrix, full on-chip traceback, measured on the board).
- DP-HLS (Cao et al., HPCA 2026): global linear 3.51M, affine 2.85M, two-piece 1.06M aln/s, all at 256 bp from
  co-simulation on AWS F1. Our board measurement of the same global-linear kernel on U50 at 256 bp is 1.61M (launch-bound).
- GACT/Darwin (Kintex-7, 1 kbp tiles of 300): 23.6k aln/s. TALCO-XDrop (F1): ≈20k aln/s on 10-kb reads, banded.
  WFA-FPGA: host finishes the CIGAR. Wu 2021 two-piece: ASIC.
- Lembas (ISCA 2026) runs tiled Smith-Waterman-Gotoh with traceback on 2× U50; only the abstract was read. Read it
  before claiming a first on U50.

The fair public baseline is therefore stock DP-HLS built and measured on the same board (column A). Against it the best
bin designs are 12.5× (linear) and 9.0× (affine), the best r3 designs 15.2× and 10.6×. Most of that is merging the
per-PE banks into wide URAM words (2 → 14 blocks); r3 adds the last +14–22 %.

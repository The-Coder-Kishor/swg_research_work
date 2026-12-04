# REPORT — radix-3 packed traceback pointers in DP-HLS on the Alveo U50

**Status: 2026-10-19.** New kernels (semi-global, local affine, banded two-piece), the cycle cuts on affine and
two-piece, TB trim and affine flag relocation were built and measured; §0.0 has the current best per algorithm.
Previous status (2026-10-17): E1–E7 have been run on hardware, and so have the follow-ups: r3 at N_B=2 and with a two-cycle
traceback loop, SW and affine (§3, §10), the fixed-cycle cuts (§3c), and compression and r3-like packing in other
DP-HLS kernels (§3d). All chip-level L2048 pairs were then re-measured back to back with a single-thread event-loop host
(2026-10-15), and stock DP-HLS was built at chip level as the public baseline (2026-10-16, §0b). The audit of
2026-10-15 (notes/audit/AUDIT_2026-10-15.md) is applied in this version, except D2 (the §1 table was not
regenerated) and D3 (the plots were not regenerated), both noted inline. Smith-Waterman at chip scale and the L256
fast-cut builds were measured on 2026-10-17 (notes/local/CHIP_RESULTS.md, notes/fast/HW_RESULTS.md §8): bin wins both.

## 0. Headline: best design with r3 vs best without r3 vs stock DP-HLS

**Clock and PE work, 2026-11-03 … 11-08 (notes/plan_runs/F.md; INTERMEDIATE_REPORT.md §7):** TBOUT=3 + TB_II=3
  (traceback output and URAM latency), FAST_COLSEL (index-free wavefront loop: all worst paths started at the loop
  index), FAST_DIFF (difference-recurrence PE: 3-bit differences instead of 16-bit scores, exact, −61 % LUT) and
  FAST_WF2 (two cells per PE per cycle). Global linear r3: 67,915 → 76,615 → 90,323 → 97,830 (1 cell) → **124,361**
  (2 cells, 16 blocks). Fair comparison: with one cell per PE and every clock fix bin clocks much higher (258 vs
  213 MHz with COLSEL), so r3 leads by only +3.2 % (COLSEL) / +11.7 % (best vs best); with two cells per PE memory
  binds again (bin 40 URAM/block → 12 blocks, r3 30 → 16) and r3 leads by +22.0 %. Other algorithms: only
  semi-global has the new clock fixes so far.

**Fmax phase (2026-11-03/04, notes/plan_runs/F.md):** a single r3 block closes at 196 MHz, so the 20-block 146 MHz
was placement/congestion. FAST_TBOUT=3 (path packed inside the TB loop) removes the 64-bank output buffer and its
long nets (r3 152 MHz, 70,187); TB_II=3 then registers the URAM output of the TB recurrence: r3 176 MHz, 76,615
aln/s (+12.8 %), at 2.6k more cycles per call. bin is PE-chain-bound (19 of 20 worst paths), so it gets TBOUT=3
only: 169 MHz, 61,742. TB_II=3 would only add cycles for bin. Not yet re-applied to the other algorithms.

### 0.00 Headline: the 2×2 matrix (2026-11-17) — read this table first

Each cell gives its **best exact result**, whatever design reaches it. GCUPS = kernel aln/s × L² / 10⁹ (L = 2048
or 256, full matrix). All rows: full traceback to the host, bit-exact vs the oracle, run-time scoring, one U50.

| | Long reads (2048-bp tiles) | Short reads (256 bp) |
|---|---|---|
| **NW (global linear)** | **1,867.4 GCUPS** — 445,212 aln/s, r3, 20 blocks PE256 × C2, **245.2 MHz stamp / 245 card** (post-route phys_opt relink 2026-11-30; was 1,829.3 at 243.1 / 240) (DEC3 traceback decider + whole-CU pblock keeping the CUs out of the SLR0 corner strip; previous 1,526.3 at 203.9 MHz) | **2,968.1 GCUPS** — 45.29M aln/s, bin, **40 engines (NB8 × NK5)**, **300 MHz** (target clock met; the same .xo as the 32-engine chip, linked with a 5th CU — 40 engines of the pre-clock-fix design failed routing): free-running fill + walker (dphls_short4) + clock fixes (dphls_short4_clk: fill look-ahead + credit register, walker stage + no-reset data, per-engine Gather merge, wide AxiW ports, per-task FSM reset ties), calls balanced over the 5 CUs (`--kb-balance`: requested 5,000, effective 5,000 = 1 call per CU; 2,957.4 at KB 2,500 balanced = 2 calls per CU); 2,939.4 at 1,250 pairs/call, 2,769.7 at 256. Was 2,386.9 with 32 engines (36.42M), 1,998.6 at 253.3 MHz |
| **SWG (local affine)** | **459.9 GCUPS** — 109,653 aln/s, 8 blocks of 256 PEs with a chasing store, banked traceback sidecar, flat fill cell and **merged strips** (one fill loop over all strips; strip skew paid once per alignment, −10.3 % cycles), CUs pinned 2 + 2 per SLR, + a profile-led clock round (dphls_swg_ms_clk: fill score look-ahead, registered reduction / tracker reset / query control / decider edges; cycle-neutral), **240.6 MHz stamp → 240 on the card** (was 238.1 → 235), at 2/−3/−2/−2; default 2/−3/−2/−1: 448.4 GCUPS (106,898). Was 450.6 (same chip without the clock round), 401.7 (same layout without merged strips), 362.0 (12 × PE128) and 320.3 | **591.8 GCUPS** — 9.03M aln/s, 8 engines, **298.3 MHz stamp / 295 card** (2026-11-30 relink: kernel clock timed at 3.0 ns + post-route phys_opt; was 582.5 at 294.1 / 290), free-running fill and walker + C-slow cell (2 interleaved pair streams per engine) + leaner cell (no shadow tracker, fused clamp, gated holds; 5-bit differences, full scoring range) + NW-short I/O fixes and fill cuts ported (fill loop kept at depth 3), 1,250 pairs per call (553.2 at 256; 583.3 measured at BWA-MEM 1/−4/−6/−1). Was 562.6 at 280.3 MHz (563.0 at BWA-MEM 1/−4/−6/−1), 523.0 at 264 MHz |

Side rows (2048 bp): semi-global linear **1,756.9 GCUPS** (418,867, r3 20 blocks PE256 on the NW-long DEC3 stack; 2026-11-30 relink with post-route phys_opt: 225.1 MHz stamp → 225 on the card, was 219.7 → 215; exact, every-pass 0 bad, 11,906 aln/J at 35.2 W; before: 1,681.1 = 400,795, and 999.8); global affine **676.7 GCUPS** (161,340; 2026-12-01 post-route phys_opt relink, 245 card; before 662.5 = 157,944, r3 12 blocks PE256 + chasing store + banked sidecar + merged strips, 241.4 MHz; was 589.4 without merged strips and 508.7 before that, r3
12 blocks PE256); NW with **fixed** scoring 1,518 GCUPS (separate row only; an older 2026-11 design, superseded by the run-time NW-long cell and due for a rebuild in the fixed-scoring table). End-to-end figures: see the measurement notes below.

**Fixed-scoring table (2026-11-30):** one bitstream per scoring scheme; same protocol as the matrix (card-measured kernel aln/s, exact on every set at that scoring, every-pass check). The comparator for each fixed-scoring row is the run-time cell of the same algorithm and length, and the scoring is always named (BWA-MEM 1/−4/−6/−1 reported alongside 2/−3/−2/−1). The run-time matrix as it stood before the fixed-scoring work is tagged `checkpoint-runtime-2026-11-30`; the matrix above includes later run-time wins (NW short 40 engines, SWG short pes7b).

| Fixed-scoring row | Scoring (compiled in) | GCUPS (aln/s) | Design | Comparator (run-time cell) |
|---|---|---|---|---|
| **SWG short (256 bp), local affine, full traceback** | 2/−3/−2/−1 | **1,053.7** (16,077,809 aln/s, median of 11, exact on all 5 card sets, **every-pass 0/22**, 56.4 W = 285,068 aln/J; 2026-12-04: the same `swg_v4_ckp` .xo relinked with the ExtraNetDelay_high placer directive + post-route phys_opt → **268.8 MHz stamp / 265 card**; +1.7 % vs 1,035.8). Before: **1,035.8** (15,805,709 aln/s, 200,000 full-length pairs, 3,125 pairs/call, median of 11, **every-pass check 0 bad of 22**, exact on all 5 card sets; power run (31 reps, every-pass 0/62) 15,762,372 aln/s at **53.1 W = 296,843 aln/J**; 2026-12-03: `swg_v4_ckp` clock round on top of `swg_v4_qr`: words-FIFO credits, registered store-read packet (latency 1), per-set write enables, 2-register tracker, token fan-out fix; +1.4 % LUT/engine; post-route phys_opt → **260.4 MHz stamp, 260 on the card** (was 242.1 / 240). Before: 956.1 (same .xo family relinked, 240 card), 944.6 (235 card, no every-pass check). Design: difference cell + 2-way C-slow fill + compile-time scoring + narrow fields with H in the column carry + carry adds in DSP48E2 (2 PE rows per DSP) + registered query-staging shift; **16 engines × 256 PEs (NB4 × NK4)**; BRAM 90 % (64 RAMB36 per engine); Vitis 2025.1 on a platform copy with the one 2019-encrypted clock-metadata wire IP replaced by AMD's plain-text copy; notes/swg_v4clk) | – | 591.8: **+78.0 %** |
| SWG short (256 bp), earlier compiled row | 2/−3/−2/−1 | **831.6** (12,689,027 at 1,250 pairs/call; 822.7 at 256) | dphls_swg_fix = the SWG research archive's swg_v4_nh on our short engine (C-slow cell, compile-time scoring, narrow unsigned-offset fields, H in the column carry), **12 engines × 256 PEs (NB4 × NK3)**, 290.2 MHz; exact on all 10 card sets, every-pass parsed 0 bad (11 reps); sustained 12.55M aln/s at 54.2 W = 231,632 aln/J (2026-11-30, card 143955) | 582.5 (8 engines, 294.1 MHz): **+42.8 %** |
| **SWG long (2048 bp), local affine, full traceback** | 2/−3/−2/−1 | **458.3** (109,269 aln/s, 16 pairs/call) | dphls_swg_ms_fix: the run-time SWG-long merged-strips design with compile-time scoring (scoring registers/broadcasts become constants, u/v/x/y 5→4 bits, ci/cd/z/s' 6→4; CU −25 % LUT), 8 blocks × PE256, LINK_SLR 2+2, post-route phys_opt, **249.9 MHz stamp / 245 card**; exact on all card sets (host-trim score check 0 at 4 sets), every-pass 0 bad; sustained 109.2k aln/s at **34.1 W = 3,200 aln/J** (run-time: 2,412 at 44.3 W) | 448.4 (run-time cell at 2/−3/−2/−1): **+2.2 %**, +33 % aln/J |
| SWG short (256 bp) | 1/−4/−6/−1 (BWA-MEM) | **1,012.8** (15,454,800 aln/s, 200,000 full-length pairs, 3,125 pairs/call, median of 11, exact on all 5 card sets at 1/−4/−6/−1, **every-pass 0/22**, 46.6 W = 331,648 aln/J; 2026-12-04: `swg_v4_ckp` with FIXED_SC 1/−4/−6/−1 (widths derive from the scoring: tx 2→3 b, cz 4→5 b, DSP lane 10→9; +10.5 % LUT/engine), 16 engines NB4 × NK4, post-route phys_opt → **256.8 MHz stamp / 255 card**; +39.7 % vs 725.1; notes/swg_v4clk). Before: **725.1** (11,063,840 at 1,250 pairs/call; 686.9 at 256; 2026-12-01: 10 engines as 5 CUs × 2 (NB2 × NK5, link-only from the NB2 .xo, post-route phys_opt), **291.8 MHz stamp / 290 card**; exact on all 10 card sets, every-pass 0 bad; 10.47M sustained at 43.0 W = 243,521 aln/J; +24.3 % vs the run-time cell 583.3). Before: **633.6** (9,667,448 at 1,250 pairs/call; 631.7 at 256) | same design at BWA-MEM scoring, 12 engines, **220.8 MHz** (wider fields: CU 146.6k vs 132.1k LUT; every process near −1 ns, 83 % route: a density/placement loss); exact on all 10 card sets, every-pass 0 bad; 9.65M sustained at 40.3 W = 239,420 aln/J (card 143958) | 583.3 (run-time cell at BWA-MEM): **+73.6 %** (725.1 was +8.6 %) |

**150-bp short reads (Illumina's standard 2×150):** NW, 48 engines (NB8 × NK6, PE160), **325 MHz** (2026-11-30: kernel clock timed at 3.0 ns at link → signed 327.8 MHz, xclbin restamped to the 325 MHz step; card DATA_CLK 325): **90.58M aln/s = 2,038.1 GCUPS** (exact on all 8 card sets, every-pass 0 bad; sustained 81.8M at 42.3 W = 1.93M aln/J). Before that, **300 MHz** (2026-11-30,
the NW-short clock fixes ported: dphls_short150_clk): **84.12M aln/s = 1,892.7 GCUPS** (150 × 150 pairs, 4,167
effective pairs/call), exact on all 8 card sets, every-pass parsed check 0 bad over 11 reps; +37 % over the 215 MHz
chip (61.40M = 1,381.5), 98 % of linear clock scaling. Sustained 76.6M aln/s at 41.0 W = 1.87M aln/J (was 1.61M).
That is 2.31× the 256-bp cell's alignments per second at 0.79× its GCUPS (shorter reads add per-pair overhead and
leave 10 of 160 PEs idle). SWG 150 bp, 10 engines (NB2 × NK5,
PE160), 273 MHz: **16.36M aln/s = 368.0 GCUPS** (1,250 pairs/call), exact on all 16 card sets at 3 scorings, every-pass
check 11/11; 2.05× the 256-bp SWG cell's aln/s at 0.70× its GCUPS. Sustained 15.38M aln/s at 49.0 W (0.31M aln/J; idle
before load read 38.0 W, unusually high, so treat this energy figure with care).

r3 (radix-3 traceback packing) is one optimisation among the others. It helps where traceback-store URAM caps the block count, i.e. the long-read NW designs (NW long and semi-global reach 20 PE256 blocks only with r3). For SWG long, r3 did not reduce URAM (the radix-3 and binary chase builds both used 544 of 640 URAMs) and closed at a lower clock (207 vs 234 MHz), so the SWG best (8 × PE256) uses binary packing. It gives nothing at 256 bp, where memory does not bind.

**How these numbers are measured (read before comparing; from notes/ideation/IDEAS_2026-11-22_system.md, H1–H9):**
- **Kernel throughput** = aln/s timed around the kernel calls only. Inputs are already in HBM, and outputs are read
  back after the timed window. End to end (host transfers included) is lower: NW-long −24 %, SWG-long −6 %; NW-short
  is PCIe-bound: 8.29M aln/s end to end with serial sync (1,038 B per pair moved), **11.02M aln/s** at KB 5000
  (13.87M at KB 250) with transfers overlapped with the kernels on the same 300 MHz chip (host-only change, exact,
  2026-11-30; `results/*_io_pk00v3_*`). **Packed 2-bit I/O chip (2026-11-30, dphls_short4_io, 32 engines, 300 MHz; 2-bit bases in, packed path codes out, ~264 B per pair moved): kernel 36.51M (= the unpacked chip), exact on all sets, every-pass 0 bad; end to end 17.23M serial (2.08×), 23.28M overlapped at KB 5000 and **27.75M** at KB 250 (2.0–2.5× the unpacked host-only overlap).** With host string conversion in the timed path (ASCII pairs in, per-pair path arrays out, 4 threads) it is 7.6M (host-bound). The 40-engine unpacked chip (45.29M kernel) is PCIe-bound at 8.58M serial; its packed-I/O twin is being linked.
- **Clock figures are xclbin stamps.** The card's clock wizard (XRT 2.14 clock_wiz) programs the 5 MHz table step at or below the stamp: verified on the card 2026-11-30 (SWG short stamped 294.1 vs restamped 290: identical aln/s). So a "294.1 MHz" chip runs at 290, "243.1" at 240, "238.1" at 235; aln/s are measured and unaffected; cycle models use the step.
- **"Exact"** = the traceback path and end cell of every pair, compared with the oracle, on the warm-up pass of each
  card run. Since 2026-11-23 the NW host also byte-compares the outputs of every timed end-to-end pass and of the sustained
  phase with that warm-up output: both NW bests re-checked with 12/12 passes identical (NW-long DEC3 436,121 aln/s,
  NW-short 30.51M). Since 2026-11-25 the compare is on the parsed records (end cell + path up to its end marker);
  bytes past the end marker are don't-care and are counted separately. Since 2026-11-25 every other cell's best is re-checked the same way, all with 0 bad passes: SWG long 6/6 (76,382 aln/s), SWG short 12/12 (7.98M), semi-global 12/12 (238,412), global affine 10/10 (121,274) (`results/*_vchk.json`, `notes/verify/allpass_rest.sh`). Every adopted cell since (NW short 300 MHz, SWG long merged strips, SWG short W5, semi-global DEC3,
  global affine merged strips) was measured with the every-pass check on: 0 bad passes. Scores are
  checked in csim only (the short and SWG kernels emit no score column). Host note (2026-11-30): the wide output writer
  of the 300 MHz NW-short chip writes up to 64 B past a call's slot when the pairs per call mod 8 is 1–4 (the headline's
  effective 3,125 is not affected); the host now pads each slot; re-run with the padded host (2026-11-30, card 143910): kb1250 36.24M, kb250, kb3 and the
  headline (36.48M) all exact with 0 bad passes — the overrun never corrupted a result.
- **SWG rows** are exact against the DP-HLS local-affine semantics. True SWG also needs the host trim, which is not in
  the timed path.
- **Inputs** are random L×L pairs (plus mix, edge and pbsim sets for exactness). Related-read throughput may differ,
  e.g. longer walks on pbsim-like pairs.
- **Pairs per kernel call (KB)** differ per cell and are stated in each cell. Energy figures come from the sustained
  row of the same build, which may use a different KB from the headline.
- **Scoring:** NW-short is card-tested at 2/−3/−1 only (csim at 4 scorings). Its valid scoring range is not yet
  enforced by the host. SWG short is card-tested at 2/−3/−2/−1, 2/−3/−2/−2, 3/−1/−1/−1 and BWA-MEM 1/−4/−6/−1 (host
  admission check enforces its 5-bit range).

### 0.0 Full results by algorithm (rows updated through 2026-11-17; first written 2026-10-19) (supersedes the 2026-10-16 table below) (event-loop host, same protocol; notes/review/NEW_RESULTS_2026-10-19.md)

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
| SWG **score-only** (no traceback; separate row — score + end coordinates only) | – | – | **111,131** @ all three scorings: 20 blocks, affine difference cell (swg_diff) + narrow trackers + KB, 202 MHz; **466.1 GCUPS**, 2,931 aln/J at 37.9 W (2026-11-12) | n/a (no traceback store, packing irrelevant) | – |
| Two-piece affine | does not build as published | 10,725: bin 4, cuts; 45.0 GCUPS, 564 aln/J | **13,710**: sep 5, cuts + II2, 119 MHz; **57.5 GCUPS**, 653 aln/J | **+15 … +28 %** (point +27.8 %; seed-sensitive, bin + cuts + II2 not built) | – |
| Smith-Waterman (local linear) | not built | **39,282**: bin + END 12, cuts; 164.8 GCUPS | 31,689: r3 + origin 10, cuts; 132.9 GCUPS | **−19 %** (LUT-bound) | – |
| Global linear 256 bp (short reads) | 846,549 (old host) | **45.29M** = **2,968.1 GCUPS** (2026-11-30): dphls_short4_clk, **40 engines (NB8 × NK5, link-only from the 32-engine .xo)**, 300 MHz (routed WNS 0.000), exact on all card sets, every-pass parsed 0 bad (11 reps), KB 2,500 balanced 45.13M, sustained 42.21M aln/s at 45.2 W = 934,401 aln/J; was **36.42M** = **2,386.9 GCUPS** (2026-11-29): dphls_short4_clk (all clock defines), 32 engines, 300 MHz, exact on all card sets, every-pass 0 bad, 882,170 aln/J at 38.8 W; was **30.50M** = **1,998.6 GCUPS** (2026-11-21): dphls_short4, 32 engines (NB8×NK4), 253.3 MHz, free-running fill + walker, loop state in struct, drop flag; host `--kb-balance`, effective 3,125 pairs/call (the 19.26M at KB 5000 was 5 calls on 4 CUs); 30.27M at 1,250 pairs/call, 28.63M = 1,876.5 at 256; 807,408 aln/J at 35.4 W; exact on 9/9 card runs, no drop flag. 40 engines of this design fail routing (attic congestion). Previous **29.33M**: bin, new short-tile engine (dphls_short): 40 engines × 256 PEs, query resident, pairs streamed back to back, 2 windowed walkers per engine, run-time scoring, 195.9 MHz; **1,922.5 GCUPS** kernel with 5,000 pairs per batch (2026-11-15; 1,809.5 at 256 per batch), 789,924 aln/J at 34.9 W (2026-11-15; exact on full 200k / mix / edge). End-to-end 7.22M aln/s (473 GCUPS) is host/PCIe-bound. Valid scorings: max(match, mismatch) − 2·gap ≤ 7 (host does not check yet). Previous: 3.16M (207.3 GCUPS) | 3.16M: r3 48, cuts + multi-batch, 162 MHz; 207.3 GCUPS (r3 not built for the new engine) | n/a (memory does not bind at 256 bp) | 32.6× |
| Banded two-piece BW500 L2048 | 2,370 (1 block) | **14,585**: bin 7 (77 MHz, 521k LUT) | sep 7 failed routing; LUT-bound at every minimap2 band ≤ 500 | r3 buys nothing | – |

Notes on the 2026-10-19 results:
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
  **Caveat (2026-11-12, notes/swg_diff/NOTES.md):** the host trim gives true SWG only when match + open + extend ≤ 0
  (checked at 2/−3/−2/−1 and 2/−3/−2/−2: 0 errors). At e.g. 3/−1/−1/−1, stock DP-HLS (and every hardware build that
  reproduces it) ends the trace at row/column 0 on a state switch, dropping a "match, gap" prefix: the trimmed score
  is 1 below true SWG on 1,529 of 20,000 full pairs. Our builds reproduce the stock count exactly.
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


### 2026-10-16 table (history)

U50, PE128, 2,048 × 2,048 full-matrix tiles, bit-exact (0 mismatches on every corr, edge, tput and pwr set; qualifiers
in §3a item 13). Same event-loop host and protocol for every design in a row, run back to back.
- **aln/s** is 60 s sustained.
- **GCUPS** = kernel-median aln/s × 2048² / 10⁹ (the JSON `gcups_kernel`). With the event-loop host, kernel and
  sustained agree within 0.1 %.
- **aln/J** = sustained aln/s ÷ mean board power (JSON `aligns_per_joule`). Board power only; host CPU is excluded.
- **GCUPS/W** = aln/J × 2048² / 10⁹.

| Algorithm | best with r3 | best without r3 | stock DP-HLS (public baseline) | r3 / bin | best / stock |
|---|---|---|---|---|---|
| **Global linear (NW)** | r3, 20 blocks (NB4×NK5), cuts + TB_II=2, 146 MHz: **[67,915](results/gl_r3_pe128_nb4_nk5_L2048_fall_ii2__full_n20000_s3_pwr_ev.json) aln/s, [284.9](results/gl_r3_pe128_nb4_nk5_L2048_fall_ii2__full_n20000_s3_tput_ev.json) GCUPS, 3,029 aln/J, 12.71 GCUPS/W** | bin, 14 blocks (NB2×NK7), cuts + TB_II=2, 172 MHz: [55,847](results/gl_bin_pe128_nb2_nk7_L2048_fall_ii2__full_n20000_s3_pwr_ev.json) aln/s, [234.3](results/gl_bin_pe128_nb2_nk7_L2048_fall_ii2__full_n20000_s3_tput_ev.json) GCUPS, 2,316 aln/J, 9.72 GCUPS/W | perpe, 2 blocks (BRAM-bound), 118 MHz: [4,476](results/gl_perpe_pe128_nb1_nk2_L2048_stock__full_n20000_s3_pwr_ev.json) aln/s, 18.8 GCUPS, 284 aln/J, 1.19 GCUPS/W | **+21.6 %** aln/s; aln/J +30.8 %, **above loaded idle +1.6 %** | r3 15.2×, bin 12.5× |
| **Global affine (Gotoh)** | by aln/s: r3 + LP, 9 blocks, 109 MHz: **[16,983](results/ga_r3_pe128_nb1_nk9_L2048_lp16k__full_n20000_s3_pwr_ovl.json) aln/s, 71.2 GCUPS, 705 aln/J, 2.96 GCUPS/W**. By aln/J: r3, 8 blocks, 112 MHz: [16,327](results/ga_r3_pe128_nb1_nk8_L2048_chip__full_n20000_s3_pwr_ev.json) aln/s, 68.5 GCUPS, **742 aln/J, 3.11 GCUPS/W** | bin, 7 blocks, 114 MHz: [14,303](results/ga_bin_pe128_nb1_nk7_L2048_chip__full_n20000_s3_pwr_ev.json) aln/s, 60.0 GCUPS, 662 aln/J, 2.78 GCUPS/W | perpe, 1 block (BRAM-bound), 85 MHz: [1,598](results/ga_perpe_pe128_nb1_nk1_L2048_stock__full_n20000_s3_pwr_ev.json) aln/s, 6.7 GCUPS, 108 aln/J, 0.45 GCUPS/W | r3 + LP **+18.7 %** (r3 +14.2 %, LP +4.0 % on top); r3 8 aln/J +12.1 % | r3 + LP 10.6×, r3 10.2×, bin 9.0× |
| **Two-piece affine** (minimap2 map-ont) | sep (r3 trits + 2 raw bits), 5 blocks, TB_II=2, 108 MHz: **[9,380](results/tp_r3_pe128_nb1_nk5_L2048_oh_sep_ii2__full_n20000_s3_pwr_ev.json) aln/s, 39.3 GCUPS, 471 aln/J, 1.97 GCUPS/W** | bin, 4 blocks, TB II=1, 113 MHz: [8,255](results/tp_bin_pe128_nb1_nk4_L2048_oh__full_n20000_s3_pwr_ev.json) aln/s, 34.6 GCUPS, 440 aln/J, 1.85 GCUPS/W | does not build as published (HLS stall, uninitialised state; §3d) | **+13.6 %** aln/s; aln/J +6.9 % | – |
| Global linear, 256 bp (old host, launch-bound) | r3, 32 blocks, 181 MHz: 900,848 aln/s (61.6 GCUPS at L=256), 51,737 aln/J; r3 NB16 did not route pre-cut; with the cuts it routes at 51 MHz: 1,034,712 aln/s (67.8 GCUPS), 0.62× bin (notes/fast/HW_RESULTS.md §8) | bin, 64 blocks, 137 MHz: 1,532,533 aln/s (105.5 GCUPS), 80,407 aln/J | perpe, 32 blocks, 161 MHz: 846,549 aln/s (60.3 GCUPS), 43,701 aln/J | bin wins (r3 ties at 32 blocks) | bin 1.81× |
| Smith-Waterman (local linear) | r3 + origin: 1 block only (16 blocks failed routing, LUT-bound). **Chip scale (event-loop, notes/local/CHIP_RESULTS.md):** best r3 + origin 10 blocks + cuts, 127 MHz: 31,689 aln/s (132.9 GCUPS), 1,532 aln/J; 12 blocks fails routing. **r3/bin 0.81** (0.89 at 10 vs 10 blocks) | bin + END, 12 blocks, 144 MHz (old host): 30,827 aln/s kernel on full pairs (129.3 GCUPS); sustained only on the mix set, 31,965–31,991 aln/s, 1,650–1,657 aln/J | not built | – | – |

How to read the r3 / bin column:
- **Global linear, credit split.** At an equal base, r3 vs bin is +7.4 % pre-cut (41,795 vs 38,914) and +10.1 %
  after the cuts at TB II=1 (52,250 vs 47,450; inside single-seed clock noise, §3a item 10). The headline +21.6 % also
  contains the TB_II=2 effect: II=2 is what lets r3's 20 blocks (540 URAM, 99 % fill) close at 146 MHz, while bin
  cannot go past 14 blocks (16 needs 576 URAM > 544; 15 needs a non-power-of-two N_B, which the output cut does not
  allow, and 3 HBM PCs per CU cap a one-block-per-CU layout at 10 CUs). Even 15 bin blocks at 172 MHz would give
  15/14 × 55,847 ≈ 59.8k, so r3 stays ≈ +13.5 % ahead; 172 MHz at 540 URAM is generous (pad4 closed at 120 MHz).
- **Global linear, energy.** The +30.8 % aln/J is nearly all board baseline power: bin's N_B=2 layout has 7 CUs and
  idles at 19.92 W loaded, r3's N_B=4 layout has 5 CUs and idles at 17.40 W. Above the loaded-idle baseline, r3 vs bin
  is +1.6 % (13,530 vs 13,324 aln/J). bin is on N_B=2 because its wider word does not fit 16 blocks at N_B=4, so the
  idle cost is a real but indirect consequence of the word width, not a dynamic-energy effect of packing (audit B2).
- **Affine, credit split.** bin + LP was never built. The r3-attributable part is r3 8 vs bin 7, +14.2 %; liveness
  pruning (a separate technique) adds +4.0 % over r3 8 (inside noise) and costs aln/J (705 vs 742). On the mix set LP
  loses its lead (§3d).
- **Two-piece.** sep at TB II=1 is +7.8 % (inside seed noise); TB_II=2 on sep adds +5.4 %. bin with TB_II=2 is 0.4 %
  slower than bin II=1, so bin II=1 is bin's best.
- **Seed noise.** Every chip point is one place-and-route run. Assuming throughput ∝ clock, ±10 MHz on one build moves
  the global-linear ratio to +13 … +30 %, and to +7 … +38 % if both builds move (audit A3, recomputed for the
  event-loop numbers).
- **Workload.** Every headline set is 20k random, unrelated full-length pairs (`tools/nw_ref.py`); fill time is
  data-independent, traceback length and LP liveness are not (§3a item 12).
- **Peak efficiency** (PE × MHz × blocks): r3 284.9 of 373.8 GCUPS (76 %), bin 234.3 of 308.2 (76 %). The rest is
  traceback and I/O.

### 0a. The old-host bias, and the fix

The hosts used for every campaign before 2026-10-15 run one thread per CU, each blocking in `xrt::run::wait()`. They
lose 1–10 % to issue jitter, and lose more with more CUs (notes/twopiece/HW_RESULTS.md §11; the mechanism is
inferred, the effect measured). So old-host ratios were biased against whichever design had more CUs. **Fixed:** the
event-loop hosts (one thread, non-blocking `run.state()` polling, 64 reused runs per CU) deliver the fastest-CU
capacity (kernel medians within 0.1–0.3 % of it, CUs finishing within 1–2 ms) and repeat within 0.1 %. Every L2048
chip pair in §0 was re-measured with them, back to back, on the same xclbins; outputs are byte-identical to the old
host's. Effect on the headlines (old host → event loop):

| pair | old host | event loop | CUs (r3 / bin) |
|---|---|---|---|
| global linear headline, TB_II=2 | +22.3 % (67,601 vs 55,260 kernel) | **+21.6 %** | 5 / 7 |
| global linear TB II=1, post-cut | +11.2 % | +10.1 % | 4 / 7 |
| global linear pre-cut chip-max | +11.2 % (tput median; the most favourable of 7 paired measurements, audit B1) | **+7.4 %** | 4 / 7 |
| affine r3 8 vs bin 7 | +14.9 % | +14.2 % | 8 / 7 |
| affine r3 + LP 9 vs bin 7 | +24.0 % | **+18.7 %** | 9 / 7 (LP was already on a near-capacity host) |
| two-piece sep 5 II=2 vs bin 4 | +4.7 … +6.6 % sustained | **+13.6 %** | 5 / 4 |

Still on the old host: the L256, SW and E5 points, the iso-memory bin 12 blocks, r3 NB2×NK8 and the pre-cut main table
in §1. Read their ratios with ±5–10 % rep noise in mind.

### 0b. Stock DP-HLS baseline (2026-10-16; notes/fast/HW_RESULTS.md §7, notes/lp_affine/CHIP_RESULTS.md §6)

Stock DP-HLS (Cao et al., HPCA 2026): per-PE traceback banks (`TB_SCHEME=0`), no cycle cuts, default memory
mapping, built at chip level on the U50 with the same LONG_TILE fix (needed for correctness at L2048, §3) and the same
HBM/port flags as every other build, and measured with the same event-loop host and protocol (corr, edge, full 20k,
20 s loaded idle, 60 s sustained). 0 mismatches on all sets.

| stock build | blocks | MHz | RAMB36 / URAM | sustained aln/s | GCUPS | W mean | loaded idle W | aln/J | aln/J above idle | GCUPS/W |
|---|---|---|---|---|---|---|---|---|---|---|
| global linear perpe NB1×NK2 | 2 | 118 | 1,052 (90 % of 1,163) / 0 | [4,476](results/gl_perpe_pe128_nb1_nk2_L2048_stock__full_n20000_s3_pwr_ev.json) | 18.8 | 15.74 | 14.78 | 284 | 4,642 | 1.19 |
| global affine perpe NB1×NK1 | 1 | 85 | 657 / 0 | [1,598](results/ga_perpe_pe128_nb1_nk1_L2048_stock__full_n20000_s3_pwr_ev.json) | 6.7 | 14.86 | 14.44 | 108 | 3,793 | 0.45 |
| two-piece | – | – | – | not buildable as published | | | | | | |
| global linear L256 perpe NB8×NK4 (old host) | 32 | 161 | LUTRAM banks | 846,549 | 60.3 (L=256) | 19.37 | – | 43,701 | – | 2.86 (L=256) |

- Per-PE banks put the whole L2048 traceback in BRAM: 526 RAMB36 per global-linear block, so 2 blocks is the stock
  maximum (a second affine block does not fit). The two stock CUs scale linearly (2,238 aln/s per CU vs 2,245 for the
  1-CU build).
- Against stock, sustained aln/s (aln/J): global linear r3 15.2× (10.7×), bin 12.5× (8.2×); affine r3 + LP 10.6×
  (6.5×), r3 10.2× (6.9×), bin 9.0× (6.2×). These are mostly block-count ratios: merging the per-PE banks into one wide
  URAM word (bin) takes global linear from 2 to 14 blocks; r3 adds the last +14–22 %. Above the loaded-idle baseline,
  stock gets 4,642 aln/J against 13,324–13,530 for bin and r3 (2.9×).
- The published DP-HLS figures (3.51M aln/s global linear, 256 bp, AWS F1) are co-simulation cycles × Fmax × blocks,
  not board measurements, and are not comparable (§4).

### 0c. GCUPS for every chip-level design

GCUPS = kernel-median aln/s × L² / 10⁹; GCUPS/W = aln/J × L² / 10⁹ (aln/J from the sustained run, mean W). "evloop"
= same-session event-loop host; "old" = per-CU-thread host (kernel and sustained can differ by several % there; the
sustained GCUPS is given in brackets where it does).

| algorithm, L | design | blocks | MHz | host | aln/s kernel | aln/s sustained | GCUPS | aln/J | GCUPS/W |
|---|---|---|---|---|---|---|---|---|---|
| GL 2048 | **r3 cuts + TBOUT=3 + TB_II=3** (2026-11-04) | 20 | 176 | evloop | 76,628 | 76,615 | **321.3** | 3,205 | **13.44** |
| GL 2048 | bin cuts + trim + TBOUT=3 + TB_II=2 (2026-11-04) | 16 | 169 | evloop | 61,738 | 61,742 | 259.0 | 2,843 | 11.92 |
| GL 2048 | **r3 cuts + TB_II=2** | 20 | 146 | evloop | 67,931 | 67,915 | **284.9** | 3,029 | **12.71** |
| GL 2048 | bin cuts + TB_II=2 | 14 | 172 | evloop | 55,857 | 55,847 | 234.3 | 2,316 | 9.72 |
| GL 2048 | r3 cuts, II=1 | 16 | 131 | evloop | 52,246 | 52,250 | 219.1 | 2,521 | 10.57 |
| GL 2048 | bin cuts, II=1 | 14 | 136 | evloop | 47,439 | 47,450 | 199.0 | 2,058 | 8.63 |
| GL 2048 | r3 pre-cut | 16 | 135 | evloop | 41,800 | 41,795 | 175.3 | 2,122 | 8.90 |
| GL 2048 | bin pre-cut | 14 | 146 | evloop | 38,919 | 38,914 | 163.2 | 1,711 | 7.18 |
| GL 2048 | stock perpe | 2 | 118 | evloop | 4,476 | 4,476 | 18.8 | 284 | 1.19 |
| GL 256 | bin | 64 | 137 | old | 1,609,980 | 1,532,533 | 105.5 (100.4) | 80,407 | 5.27 |
| GL 256 | bin | 32 | 181 | old | 940,334 | 904,137 | 61.6 (59.3) | 51,493 | 3.37 |
| GL 256 | r3 | 32 | 181 | old | 940,450 | 900,848 | 61.6 (59.0) | 51,737 | 3.39 |
| GL 256 | stock perpe | 32 | 161 | old | 920,286 | 846,549 | 60.3 (55.5) | 43,701 | 2.86 |
| GL 256 | bin, no cuts (re-measured) | 64 | 137 | evloop | 1,629,248 | 1,676,636 | 109.9 | 87,443 | 5.73 |
| GL 256 | bin + cuts | 64 | 86 | evloop | 1,429,695 | 1,472,878 | 96.5 | 81,648 | 5.35 |
| GL 256 | r3 + cuts | 64 | 51 | evloop | 1,034,886 | 1,034,712 | 67.8 | 60,357 | 3.96 |
| GL 256 | r3 / bin, no cuts | 32 | 181 | evloop | 946,450 / 946,629 | 946,622 / 946,642 | 62.0 | 54,265 / 53,851 | 3.56 / 3.53 |
| GL 256 | **bin + cuts + multi-batch K=64** (2026-11-02) | 48 | 161 | evloop | 3,165,944 | 3,163,948 | **207.3** | **132,370** | **8.67** |
| GL 256 | r3 + cuts + multi-batch K=64 (2026-11-02) | 48 | 162 | evloop | 3,160,954 | 3,162,471 | 207.3 | 129,925 | 8.51 |
| affine 2048 | **r3 + LP** | 9 | 109 | evloop | 16,985 | 16,983 | **71.2** | 705 | 2.96 |
| affine 2048 | r3 | 8 | 112 | evloop | 16,327 | 16,327 | 68.5 | 742 | **3.11** |
| affine 2048 | bin | 7 | 114 | evloop | 14,303 | 14,303 | 60.0 | 662 | 2.78 |
| affine 2048 | stock perpe | 1 | 85 | evloop | 1,598 | 1,598 | 6.7 | 108 | 0.45 |
| two-piece 2048 | **sep + TB_II=2** | 5 | 108 | evloop | 9,380 | 9,380 | **39.3** | 471 | **1.97** |
| two-piece 2048 | sep, II=1 | 5 | 96 | evloop | 8,902 | 8,902 | 37.3 | 458 | 1.92 |
| two-piece 2048 | bin, II=1 | 4 | 113 | evloop | 8,255 | 8,255 | 34.6 | 440 | 1.85 |
| two-piece 2048 | bin + TB_II=2 | 4 | 118 | evloop | 8,220 | 8,221 | 34.5 | 438 | 1.84 |
| SW 2048 | bin + END | 12 | 144 | old | 30,827 (full set) | 31,965–31,991 (mix set only) | 129.3 | 1,650–1,657 (mix) | 4.40 (mix cells) |
| SW 2048 | r3 + origin | 1 | 150 | old | 2,802 | – | 11.8 | – | – |
| SW 2048 | **bin + END + cuts** | 12 | 131 | evloop | 39,284 | 39,282 | **164.8** | 1,832 | **7.69** |
| SW 2048 | bin + END, no cuts (re-measured) | 12 | 144 | evloop | 31,250 | 31,249 | 131.1 | 1,523 | 6.39 |
| SW 2048 | bin + END + cuts | 10 | 143 | evloop | 35,421 | 35,422 | 148.6 | 1,687 | 7.08 |
| SW 2048 | **r3 + origin + cuts** | 10 | 127 | evloop | 31,689 | 31,689 | 132.9 | 1,532 | 6.43 |
| SW 2048 | r3 + origin, no cuts | 10 | 133 | evloop | 24,224 | 24,223 | 101.6 | 1,220 | 5.12 |

- JSONs: `results/<build>__full_n20000_s3_{tput_ev,pwr_ev}.json` (global linear, affine bin/r3, two-piece),
  `…_lp16k__full_n20000_s3_{tput_ovl,pwr_ovl}.json` (LP), `…_stock__full_n20000_s3_{tput_ev,pwr_ev}.json` (stock),
  `gl_*_pe64_*_L256__{full_n100000_s3_tput,full_n20000_s3_pwr}.json` (L256), `sl_*` (SW). Every number in NOVELTY.md
  and notes/novelty/BEST_DESIGNS.md traces to the same files.
- SW's GCUPS/W uses the mix set's actual cell count (`gcups_kernel` 85.0 ÷ 19.31 W), because its only power runs are
  on mix pairs, which are shorter than 2048.

### 0d. Other findings (unchanged by the re-measure)

URAM per block after place-and-route matches the model exactly: 36 for bin, 27 for r3. The 256-bit bin word needs
4 URAM columns; the 205-bit r3 word needs 3. All runs are bit-exact against the oracle (qualifiers in §3a item 13).

Where memory does not bind, radix-3 buys nothing:
- **Short reads (256 bp):** per-cycle throughput and board power are identical to bin within 0.3 % and 0.2 W at
  every iso-clock point. r3 costs −9 to −13 % Fmax at N_B=1 where the traceback decode is on the critical path
  (PE32/36/45); elsewhere −3 to −8 % (PE60/65, PE128 L256) or a gain (PE64: r3 224 vs bin 206 MHz).
- **L1024 control:** 16 blocks each, bin 147k vs r3 133k aln/s (−9.7 % throughput; Fmax 155 vs 177 MHz, −12.4 %;
  per-call overhead dilutes the clock); identical at 155 MHz.

Two other places where radix-3 wins:
- **Shared 72-bit write port (E6, PE45):** r3 keeps II=1 where bin drops to II=2. +41 % aln/s (+33 % at the
  same 224 MHz).
- **PE128 L256 on-chip:** 6 RAMB36 against 7.5. (PE45's 1 URAM against 5 RAMB36 is a pool swap between primitives,
  not an area saving, like PE60/64 in §2.)

Merging itself, (a)→(b), matters more than radix-3 at short lengths: −30 % LUT at N_B=8, +12 % Fmax, −1.8 W,
**+18 % aln/J**. At L2048 per-PE banks (a) need 512–526 RAMB36 per block, so at most 2 blocks fit on the chip (§0b).

**10-kb reads (E5, old host, pre-cut builds only, bit-exact on 1.28M / 24.6k tiles):** 2,048-bp tiles: r3 16 blocks
7.13k reads/s, bin 14 blocks 5.69k, bin 12 blocks 5.62k. 256-bp tiles: bin = r3 = 11.4k reads/s at 32 blocks (bin's
64-block build: 17.3k). The fastest way to align these reads uses small tiles, where r3 buys nothing; 256-bp tiles do
lose score on reads with 20–100 bp indels (§3a). The post-cut r3 build was not run on E5; it projects to about 11.4–13.4k
reads/s, which narrows 256-bp tiles' lead to 1.5–1.8× (§3a).

### 0e. History: pre-cut headline (old host, 2026-10-13), corrected

Kept for reference; superseded by §0. Best of each design per chip, pre-cut kernel, TB II=1, default scoring
(2/−3/−1):
- **r3 best:** PE128, 16 blocks (NB4×NK4), 432 URAM, 135 MHz: 41.2k aln/s kernel median on the old host (173 GCUPS);
  event loop 41,795 sustained. 20 blocks (540 URAM) closes only at 95 MHz and gives less (29.4k median; 37.0k in the
  best `HOST_CU_TIMES` diagnostic rep, §8).
- **bin best:** PE128, 14 blocks (NB2×NK7, 504 URAM), 146 MHz: 37.0k aln/s old host (155 GCUPS); event loop 38,914.
  bin 12 blocks at 432 URAM gives 31.7k; bin PE256 12 blocks closes at 97 MHz and gives 32.5k; bin 15 blocks with
  padded I/O (`dphls_pad/`) closes at 120 MHz → 32.5k, or 68.6 MHz → 17.3k (§3).
- **Ratio:** the committed old-host figure was +11 % (tput median 41,174 vs 37,017). That is the most favourable of
  seven paired old-host measurements of the same bitstreams: paired median +5.9 % (range +3.7 … +11.2 %), pooled
  medians +8.8 % (audit B1). Best reps from the same tput files give +8.9 % (41,326 vs 37,948). **Event loop: +7.4 %.**
  At 2/−3/−2 the old-host ratio was +9.3 %. The **+30 %** figure is iso-memory (both at 432 URAM, 16 vs 12 blocks),
  not per chip.
- **Topology checked both ways (2026-10-13):** r3 at bin's N_B=2 topology is worse: NB2×NK8 (16 blocks) 133 MHz →
  38.2k, NB2×NK9 (18 blocks) 111 MHz → 35.8k. r3 NB4×NK5 with TB II=2 pre-cut: 125 MHz → 39.7k.
- **Energy (old host):** r3 2,042 vs bin 1,636 aln/J (+25 %); event loop 2,122 vs 1,711 (+24.1 %), above loaded
  idle +4.5 %.
- **Caveats:** single P&R seed per point; PE128 is where r3 needs 3 URAM columns vs bin's 4 (at PE64 the gain is
  zero).


## 1. Main table (bit-exact; kernel-only / end-to-end, median of 5)

L≤270: 100k full-length pairs. L1024/L2048: 20k pairs (§3). Board power: 60 s at 1 s sampling. All sets are random,
unrelated full-length pairs (`tools/nw_ref.py`); fill time does not depend on the data (§3a item 12).

**Scope.** This is the pre-cut campaign on the old per-CU-thread host (§0a). The post-cut builds (`fall`, `fnoio`,
`fall_ii2`) are in §3c, and the event-loop re-measure of the L2048 chip points and the stock baseline are in §0 and §3c;
`scripts/report_table.py` now emits the post-cut rows too, but this table was not regenerated. Board W here is the
median over the sustained window; aln/J is sustained aln/s ÷ mean W.

| Config | Design | MHz | aln/s kernel | aln/s e2e | GCUPS k | Board W | aln/J | TB mem / block | iso-MHz aln/s kernel |
|---|---|---|---|---|---|---|---|---|---|
| PE36 NB1 (E3) | (a) perpe | 257 | [42,952](results/gl_perpe_pe36_nb1_nk1_L252__full_n100000_s3_tput.json) | 42,755 | 2.73 | [14.73](results/gl_perpe_pe36_nb1_nk1_L252__full_n20000_s3_pwr.json) | 2,918 | 2312 LUTRAM | [38,476](results/gl_perpe_pe36_nb1_nk1_L252_f220__full_n100000_s3_tput.json) @220 |
|  | (b) bin | 253 | [42,826](results/gl_bin_pe36_nb1_nk1_L252__full_n100000_s3_tput.json) | 42,652 | 2.72 | [14.65](results/gl_bin_pe36_nb1_nk1_L252__full_n20000_s3_pwr.json) | 2,917 | 1 URAM | [38,409](results/gl_bin_pe36_nb1_nk1_L252_f220__full_n100000_s3_tput.json) @220 |
|  | (c) r3 | 220 | [38,417](results/gl_r3_pe36_nb1_nk1_L252__full_n100000_s3_tput.json) | 38,312 | 2.44 | [14.64](results/gl_r3_pe36_nb1_nk1_L252__full_n20000_s3_pwr.json) | 2,629 | 1 URAM | (native) @220 |
| PE45 NB1 (E3) | (a) perpe | 243 | [40,574](results/gl_perpe_pe45_nb1_nk1_L270__full_n100000_s3_tput.json) | 40,390 | 2.96 | [14.76](results/gl_perpe_pe45_nb1_nk1_L270__full_n20000_s3_pwr.json) | 2,743 | 2698 LUTRAM | [38,327](results/gl_perpe_pe45_nb1_nk1_L270_f217__full_n100000_s3_tput.json) @217 |
|  | (b) bin | 238 | [40,546](results/gl_bin_pe45_nb1_nk1_L270__full_n100000_s3_tput.json) | 40,343 | 2.96 | [14.64](results/gl_bin_pe45_nb1_nk1_L270__full_n20000_s3_pwr.json) | 2,771 | 5 RAMB36 | [38,341](results/gl_bin_pe45_nb1_nk1_L270_f217__full_n100000_s3_tput.json) @217 |
|  | (c) r3 | 217 | [38,368](results/gl_r3_pe45_nb1_nk1_L270__full_n100000_s3_tput.json) | 38,180 | 2.80 | [14.64](results/gl_r3_pe45_nb1_nk1_L270__full_n20000_s3_pwr.json) | 2,623 | 1 URAM | (native) @217 |
| PE32 NB1 (E3) | (a) perpe | 258 | [40,807](results/gl_perpe_pe32_nb1_nk1_L256_clkA__full_n100000_s3_tput.json) | 40,606 | 2.67 | [14.70](results/gl_perpe_pe32_nb1_nk1_L256_clkA__full_n20000_s3_pwr.json) | 2,774 | n/a (no trio baseline) | [36,702](results/gl_perpe_pe32_nb1_nk1_L256_clkA_f223__full_n100000_s3_tput.json) @223 |
|  | (b) bin | 249 | [39,034](results/gl_bin_pe32_nb1_nk1_L256__full_n100000_s3_tput.json) | 38,892 | 2.56 | [14.64](results/gl_bin_pe32_nb1_nk1_L256__full_n20000_s3_pwr.json) | 2,667 | n/a (no trio baseline) | [36,751](results/gl_bin_pe32_nb1_nk1_L256_f223__full_n100000_s3_tput.json) @223 |
|  | (c) r3 | 223 | [36,684](results/gl_r3_pe32_nb1_nk1_L256__full_n100000_s3_tput.json) | 36,564 | 2.40 | [14.65](results/gl_r3_pe32_nb1_nk1_L256__full_n20000_s3_pwr.json) | 2,507 | n/a (no trio baseline) | (native) @223 |
| PE60 NB1 (E3) | (a) perpe | 247 | [50,825](results/gl_perpe_pe60_nb1_nk1_L240__full_n100000_s3_tput.json) | 50,586 | 2.93 | [14.77](results/gl_perpe_pe60_nb1_nk1_L240__full_n20000_s3_pwr.json) | 3,444 | 2287 LUTRAM | [47,784](results/gl_perpe_pe60_nb1_nk1_L240_f239__full_n100000_s3_tput.json) @239 |
|  | (b) bin | 248 | [50,876](results/gl_bin_pe60_nb1_nk1_L240__full_n100000_s3_tput.json) | 50,533 | 2.93 | [14.70](results/gl_bin_pe60_nb1_nk1_L240__full_n20000_s3_pwr.json) | 3,459 | 2 URAM | [47,756](results/gl_bin_pe60_nb1_nk1_L240_f239__full_n100000_s3_tput.json) @239 |
|  | (c) r3 | 239 | [47,734](results/gl_r3_pe60_nb1_nk1_L240__full_n100000_s3_tput.json) | 47,465 | 2.75 | [14.64](results/gl_r3_pe60_nb1_nk1_L240__full_n20000_s3_pwr.json) | 3,259 | 5.5 RAMB36 | (native) @239 |
| PE64 NB1 (E3) | (a) perpe | 241 | [47,820](results/gl_perpe_pe64_nb1_nk1_L256__full_n100000_s3_tput.json) | 47,553 | 3.13 | [14.83](results/gl_perpe_pe64_nb1_nk1_L256__full_n20000_s3_pwr.json) | 3,226 | 2623 LUTRAM | [42,237](results/gl_perpe_pe64_nb1_nk1_L256_f206__full_n100000_s3_tput.json) @206 |
|  | (b) bin | 206 | [42,259](results/gl_bin_pe64_nb1_nk1_L256__full_n100000_s3_tput.json) | 42,034 | 2.77 | [14.74](results/gl_bin_pe64_nb1_nk1_L256__full_n20000_s3_pwr.json) | 2,866 | 2 URAM | (native) @206 |
|  | (c) r3 | 224 | [44,873](results/gl_r3_pe64_nb1_nk1_L256__full_n100000_s3_tput.json) | 44,634 | 2.94 | [14.67](results/gl_r3_pe64_nb1_nk1_L256__full_n20000_s3_pwr.json) | 3,058 | 6 RAMB36 | [42,269](results/gl_r3_pe64_nb1_nk1_L256_f206__full_n100000_s3_tput.json) @206 |
| PE65 NB1 (E3) | (a) perpe | 184 | [37,867](results/gl_perpe_pe65_nb1_nk1_L260__full_n100000_s3_tput.json) | 37,675 | 2.56 | [14.72](results/gl_perpe_pe65_nb1_nk1_L260__full_n20000_s3_pwr.json) | 2,571 | 2669 LUTRAM |  |
|  | (b) bin | 217 | [42,459](results/gl_bin_pe65_nb1_nk1_L260__full_n100000_s3_tput.json) | 42,201 | 2.87 | [14.64](results/gl_bin_pe65_nb1_nk1_L260__full_n20000_s3_pwr.json) | 2,899 | 2 URAM | [42,375](results/gl_bin_pe65_nb1_nk1_L260_f211__full_n100000_s3_tput.json) @211 |
|  | (c) r3 | 211 | [42,323](results/gl_r3_pe65_nb1_nk1_L260__full_n100000_s3_tput.json) | 42,080 | 2.86 | [14.67](results/gl_r3_pe65_nb1_nk1_L260__full_n20000_s3_pwr.json) | 2,886 | 6 RAMB36 | (native) @211 |
| PE128 NB1 (E3) | (a) perpe | 206 | [47,192](results/gl_perpe_pe128_nb1_nk1_L256__full_n100000_s3_tput.json) | 46,917 | 3.09 | [14.89](results/gl_perpe_pe128_nb1_nk1_L256__full_n20000_s3_pwr.json) | 3,168 | 3582 LUTRAM | [44,189](results/gl_perpe_pe128_nb1_nk1_L256_f186__full_n100000_s3_tput.json) @186 |
|  | (b) bin | 202 | [47,122](results/gl_bin_pe128_nb1_nk1_L256__full_n100000_s3_tput.json) | 46,856 | 3.09 | [14.82](results/gl_bin_pe128_nb1_nk1_L256__full_n20000_s3_pwr.json) | 3,179 | 7.5 RAMB36 | [44,194](results/gl_bin_pe128_nb1_nk1_L256_f186__full_n100000_s3_tput.json) @186 |
|  | (c) r3 | 186 | [44,172](results/gl_r3_pe128_nb1_nk1_L256__full_n100000_s3_tput.json) | 43,941 | 2.89 | [14.77](results/gl_r3_pe128_nb1_nk1_L256__full_n20000_s3_pwr.json) | 2,990 | 6 RAMB36 | (native) @186 |
| PE45 NB1, one 72-b TB port (E6) | (b) bin | 224 | [28,846](results/gl_bin_pe45_nb1_nk1_L270_p72__full_n100000_s3_tput.json) | 28,736 | 2.10 | [14.66](results/gl_bin_pe45_nb1_nk1_L270_p72__full_n20000_s3_pwr.json) | 1,968 | 8 RAMB36 | (native) @224 |
|  | (c) r3 | 241 | [40,646](results/gl_r3_pe45_nb1_nk1_L270_p72__full_n100000_s3_tput.json) | 40,412 | 2.96 | [14.65](results/gl_r3_pe45_nb1_nk1_L270_p72__full_n20000_s3_pwr.json) | 2,771 | 4 RAMB36 | [38,482](results/gl_r3_pe45_nb1_nk1_L270_p72_f224__full_n100000_s3_tput.json) @224 |
| PE64 NB4 NK4 (E1/E2) | (a) perpe | 180 | [472,404](results/gl_perpe_pe64_nb4_nk4_L256__full_n100000_s3_tput.json) | 448,810 | 30.96 | [17.52](results/gl_perpe_pe64_nb4_nk4_L256__full_n20000_s3_pwr.json) | 26,408 | 2623 LUTRAM |  |
|  | (b) bin | 185 | [474,780](results/gl_bin_pe64_nb4_nk4_L256__full_n100000_s3_tput.json) | 452,248 | 31.12 | [16.49](results/gl_bin_pe64_nb4_nk4_L256__full_n20000_s3_pwr.json) | 28,225 | 2 URAM | (native) @185 |
|  | (c) r3 | 198 | [479,356](results/gl_r3_pe64_nb4_nk4_L256__full_n100000_s3_tput.json) | 455,166 | 31.42 | [16.44](results/gl_r3_pe64_nb4_nk4_L256__full_n20000_s3_pwr.json) | 28,524 | 6 RAMB36 | [475,830](results/gl_r3_pe64_nb4_nk4_L256_f185__full_n100000_s3_tput.json) @185 |
| PE64 NB8 NK4 (E2) | (a) perpe | 161 | [920,286](results/gl_perpe_pe64_nb8_nk4_L256__full_n100000_s3_tput.json) | 838,261 | 60.31 | [19.38](results/gl_perpe_pe64_nb8_nk4_L256__full_n20000_s3_pwr.json) | 43,701 | 2623 LUTRAM |  |
|  | (b) bin | 181 | [940,334](results/gl_bin_pe64_nb8_nk4_L256__full_n100000_s3_tput.json) | 847,372 | 61.63 | [17.56](results/gl_bin_pe64_nb8_nk4_L256__full_n20000_s3_pwr.json) | 51,493 | 2 URAM |  |
|  | (c) r3 | 181 | [940,450](results/gl_r3_pe64_nb8_nk4_L256__full_n100000_s3_tput.json) | 854,138 | 61.63 | [17.42](results/gl_r3_pe64_nb8_nk4_L256__full_n20000_s3_pwr.json) | 51,737 | 6 RAMB36 |  |
| PE64 NB10 NK4 (E2) | (a) perpe | 140 | [132,055](results/gl_perpe_pe64_nb10_nk4_L256__full_n100000_s3_tput.json) | 129,109 | 8.65 | [17.76](results/gl_perpe_pe64_nb10_nk4_L256__full_n20000_s3_pwr.json) | 7,232 | 2623 LUTRAM |  |
|  | (b) bin | 180 | [135,973](results/gl_bin_pe64_nb10_nk4_L256__full_n100000_s3_tput.json) | 132,157 | 8.91 | [17.09](results/gl_bin_pe64_nb10_nk4_L256__full_n20000_s3_pwr.json) | 7,592 | 2 URAM |  |
|  | (c) r3 | 182 | [133,160](results/gl_r3_pe64_nb10_nk4_L256__full_n100000_s3_tput.json) | 133,708 | 8.73 | [16.89](results/gl_r3_pe64_nb10_nk4_L256__full_n20000_s3_pwr.json) | 7,694 | 6 RAMB36 |  |
| PE64 NB16 NK4 (E2) | (b) bin | 137 | [1,609,980](results/gl_bin_pe64_nb16_nk4_L256__full_n100000_s3_tput.json) | 1,480,078 | 105.51 | [19.06](results/gl_bin_pe64_nb16_nk4_L256__full_n20000_s3_pwr.json) | 80,407 | 2 URAM |  |
| PE128 NB4 NK4 L1024, 16 blocks (E4 control) | (b) bin | 177 | [147,282](results/gl_bin_pe128_nb4_nk4_L1024__full_n20000_s3_tput.json) | 137,506 | 154.44 | [19.26](results/gl_bin_pe128_nb4_nk4_L1024__full_n20000_s3_pwr.json) | 7,600 | n/a (no trio baseline) | [133,080](results/gl_bin_pe128_nb4_nk4_L1024_f155__full_n20000_s3_tput.json) @155 |
|  | (c) r3 | 155 | [132,993](results/gl_r3_pe128_nb4_nk4_L1024__full_n20000_s3_tput.json) | 124,378 | 139.45 | [19.12](results/gl_r3_pe128_nb4_nk4_L1024__full_n20000_s3_pwr.json) | 6,884 | n/a (no trio baseline) | (native) @155 |
| PE128 NB1 L2048 (E4) | (a) perpe | 119 | [2,244](results/gl_perpe_pe128_nb1_nk1_L2048__full_n20000_s3_tput.json) | 2,239 | 9.41 | [15.02](results/gl_perpe_pe128_nb1_nk1_L2048__full_n20000_s3_pwr.json) | 149 | 512 RAMB36 |  |
|  | (b) bin | 165 | [3,198](results/gl_bin_pe128_nb1_nk1_L2048__full_n20000_s3_tput.json) | 3,190 | 13.41 | [14.97](results/gl_bin_pe128_nb1_nk1_L2048__full_n20000_s3_pwr.json) | 214 | 36 URAM | [2,816](results/gl_bin_pe128_nb1_nk1_L2048_f149__full_n20000_s3_tput.json) @149 |
|  | (c) r3 | 149 | [2,815](results/gl_r3_pe128_nb1_nk1_L2048__full_n20000_s3_tput.json) | 2,810 | 11.81 | [14.88](results/gl_r3_pe128_nb1_nk1_L2048__full_n20000_s3_pwr.json) | 189 | 27 URAM | (native) @149 |
| PE128 L2048, iso-memory 432 URAM (E4): bin 12 blocks / r3 16 blocks | (b) bin | 142 | [31,749](results/gl_bin_pe128_nb4_nk3_L2048__full_n20000_s3_tput.json) | 31,621 | 133.17 | [18.78](results/gl_bin_pe128_nb4_nk3_L2048__full_n20000_s3_pwr.json) | 1,701 | 36 URAM | [31,036](results/gl_bin_pe128_nb4_nk3_L2048_f135__full_n20000_s3_tput.json) @135 |
|  | (c) r3 | 135 | [41,174](results/gl_r3_pe128_nb4_nk4_L2048__full_n20000_s3_tput.json) | 38,435 | 172.70 | [19.68](results/gl_r3_pe128_nb4_nk4_L2048__full_n20000_s3_pwr.json) | 2,042 | 27 URAM | (native) @135 |
| PE128 L2048, max-fit (E4): bin 14 blocks NB2 NK7, 504 URAM / r3 20 blocks, 540 URAM | (b) bin | 146 | [37,017](results/gl_bin_pe128_nb2_nk7_L2048__full_n20000_s3_tput.json) | 35,869 | 155.26 | [22.64](results/gl_bin_pe128_nb2_nk7_L2048__full_n20000_s3_pwr.json) | 1,636 | 36 URAM |  |
|  | (c) r3 | 95 | [29,402](results/gl_r3_pe128_nb4_nk5_L2048__full_n20000_s3_tput.json) | 29,582 | 123.32 | [19.32](results/gl_r3_pe128_nb4_nk5_L2048__full_n20000_s3_pwr.json) | 1,749 | 27 URAM |  |
| PE128 L2048, r3 20 blocks, decode-first + spec-next (E4) | (c) r3 | 97 | [29,965](results/gl_r3_pe128_nb4_nk5_L2048_spec__full_n20000_s3_tput.json) | 32,946 | 125.68 | [19.20](results/gl_r3_pe128_nb4_nk5_L2048_spec__full_n20000_s3_pwr.json) | 1,706 | 27 URAM |  |
| PE256 NB1 L2048 (E4 bias check) | (b) bin | 154 | [4,262](results/gl_bin_pe256_nb1_nk1_L2048__full_n20000_s3_tput.json) | 4,249 | 17.87 | [15.15](results/gl_bin_pe256_nb1_nk1_L2048__full_n20000_s3_pwr.json) | 281 | n/a (no trio baseline) |  |
|  | (c) r3 | 152 | [4,262](results/gl_r3_pe256_nb1_nk1_L2048__full_n20000_s3_tput.json) | 4,248 | 17.87 | [15.03](results/gl_r3_pe256_nb1_nk1_L2048__full_n20000_s3_pwr.json) | 284 | n/a (no trio baseline) |  |
| PE256 L2048 (E4 bias check): bin 12 blocks / r3 16 blocks | (b) bin | 97 | [32,477](results/gl_bin_pe256_nb4_nk3_L2048__full_n20000_s3_tput.json) | 31,529 | 136.22 | [18.69](results/gl_bin_pe256_nb4_nk3_L2048__full_n20000_s3_pwr.json) | 1,706 | n/a (no trio baseline) |  |
| PE36 NB1, one 72-b TB port (E6) | (b) bin | 255 | [43,118](results/gl_bin_pe36_nb1_nk1_L252_p72__full_n100000_s3_tput.json) | 42,873 | 2.74 | [14.61](results/gl_bin_pe36_nb1_nk1_L252_p72__full_n20000_s3_pwr.json) | 2,951 | 4 RAMB36 |  |
|  | (c) r3 | 223 | [38,562](results/gl_r3_pe36_nb1_nk1_L252_p72__full_n100000_s3_tput.json) | 38,371 | 2.45 | [14.62](results/gl_r3_pe36_nb1_nk1_L252_p72__full_n20000_s3_pwr.json) | 2,636 | 3.5 RAMB36 |  |
| PE64 NB1, one 72-b TB port (E6) | (b) bin | 230 | [36,923](results/gl_bin_pe64_nb1_nk1_L256_p72__full_n100000_s3_tput.json) | 36,763 | 2.42 | [14.66](results/gl_bin_pe64_nb1_nk1_L256_p72__full_n20000_s3_pwr.json) | 2,518 | 8 RAMB36 |  |
|  | (c) r3 | 206 | [33,551](results/gl_r3_pe64_nb1_nk1_L256_p72__full_n100000_s3_tput.json) | 33,399 | 2.20 | [14.66](results/gl_r3_pe64_nb1_nk1_L256_p72__full_n20000_s3_pwr.json) | 2,289 | 8 RAMB36 |  |
| PE128 L2048, symmetric topology NB2 (E4): r3 16 blocks NK8 / 18 blocks NK9 | (c) r3 | 133 | [38,168](results/gl_r3_pe128_nb2_nk8_L2048__full_n20000_s3_tput.json) | 36,669 | 160.09 | [22.50](results/gl_r3_pe128_nb2_nk8_L2048__full_n20000_s3_pwr.json) | 1,713 | n/a (no trio baseline) |  |
|  | (c) r3 | 111 | [35,823](results/gl_r3_pe128_nb2_nk9_L2048__full_n20000_s3_tput.json) | 32,129 | 150.25 | [22.54](results/gl_r3_pe128_nb2_nk9_L2048__full_n20000_s3_pwr.json) | 1,608 | n/a (no trio baseline) |  |
| PE128 L2048, r3 20 blocks, TB loop II=2 (E4 Fmax probe) | (c) r3 | 125 | [39,707](results/gl_r3_pe128_nb4_nk5_L2048_ii2__full_n20000_s3_tput.json) | 35,926 | 166.54 | [20.25](results/gl_r3_pe128_nb4_nk5_L2048_ii2__full_n20000_s3_pwr.json) | 2,063 | n/a (no trio baseline) |  |
| PE128 L2048, bin 15 blocks with I/O padding: NB5→8 lanes × NK3 / NB3→4 lanes × NK5 | (b) bin | 68 | [17,318](results/gl_bin_pe128_nb5_nk3_L2048_pad8__full_n20000_s3_tput.json) | 16,483 | 72.64 | [16.98](results/gl_bin_pe128_nb5_nk3_L2048_pad8__full_n20000_s3_pwr.json) | 1,067 | n/a (no trio baseline) |  |
|  | (b) bin | 120 | [32,499](results/gl_bin_pe128_nb3_nk5_L2048_pad4__full_n20000_s3_tput.json) | 30,232 | 136.31 | [19.12](results/gl_bin_pe128_nb3_nk5_L2048_pad4__full_n20000_s3_pwr.json) | 1,717 | n/a (no trio baseline) |  |

The table is generated by `scripts/report_table.py`. "iso" is the faster design re-stamped to the slowest
design's clock in its group; "(native)" marks the design that sets that clock. In the iso-memory rows the two
designs have different block counts by construction.

Result files are named `results/<build>__full_n<N>_s3_tput.json` (throughput),
`results/<build>__full_n20000_s3_pwr.json` (60 s, 1 s power sampling),
`results/<build>__mix_n10000_s2_corr.json` and `results/<build>__edge_n2000_s4_edge.json` (correctness).
Re-stamped (iso-frequency) builds carry a `_fNNN` suffix. The numbers in this table come from
[results/summary.csv](results/summary.csv), which `scripts/parse_reports.py` generates. summary.csv was not
regenerated after 2026-10-14, so the affine chip, LP, two-piece, event-loop and stock numbers in §0, §3c and §3d are
taken directly from the result JSONs named there.

Kernel and e2e columns are medians computed independently over the reps, so e2e can exceed kernel when the reps are
noisy (for example r3 NB4×NK5 `_spec`: 29,965 kernel, 32,946 e2e). It is not an error.

## 2. Where the gain came from (and where it didn't)

**Width quantization: a real gain, at specific PE counts only.**
[e3_tbmem_vs_pe](plots/e3_tbmem_vs_pe.png) and [results/mem_check.json](results/mem_check.json) give TB memory
per block as AlignStatic minus a per-PE non-TB baseline. Where the perpe banks are listed explicitly, this
cross-checks to within 2 LUTRAM.

| N_PE (L) | bin word → placed | r3 word → placed | verdict |
|---|---|---|---|
| 36 (252) | 72 b → 1 URAM | 64 b → 1 URAM | no gain: both fit one 72-b URAM column |
| 45 (270) | 90 b → 5 RAMB36 | 72 b → 1 URAM | r3 fits one URAM exactly; bin spills to BRAM: a pool swap, not a like-for-like saving |
| 60 (240) | 120 b → 2 URAM | 96 b → 5 RAMB36 + 1 RAMB18 | different pools, no saving |
| 64 / 65 | 128/130 b → 2 URAM | 103/104 b → 6 RAMB36 | different pools, no saving |
| 128 (256) | 256 b → 7.5 RAMB36 | 208 b → 6 RAMB36 | −20 % BRAM |

Vivado's AUTO mapping switches primitive between schemes, so most pairs are not like-for-like. mem_model.py matches
every placement in its own primitive, with one exception: for r3's 96–104-bit words it predicts 4.5 RAMB36-equivalents
(optimal 512×36 RAMB18 tiling), and Vivado used 512×72 RAMB36 tiles (5.5–6).

At L=256 none of this limits N_B. Blocks are LUT-bound (§4), and the U50 user region has 544 URAM (of 640) and ~1,344 RAMB36, against
2 URAM or 6 RAMB36 per block. At L=2048 the same width step decides how many blocks fit (§3).

**Write port count (E6): the clearest r3 win.** The test is one 72-bit TB write port per block, with partitioning
forbidden. HLS wavefront II:

| PE | bin | r3 |
|---|---|---|
| 36 | 1 | 1 |
| 45 | 2 | 1 |
| 64 | 2 | 2 |

This is exactly the ⌈W/72⌉ prediction, so the model was tested in both directions. On hardware at PE45, r3 is
+41 % aln/s (+33 % measured at the same 224 MHz: 38.5k vs 28.8k). The two control points on hardware (equal II)
go to bin on clock: PE36 bin 43.1k @255 vs r3 38.6k @223; PE64 bin 36.9k @230 vs r3 33.6k @206. Per cycle r3 is
within 2 % of bin at both, so the port model holds and the E6 win is specific to widths where ⌈W/72⌉ differs.

**Fmax: radix-3's cost.** At N_B=1, r3's critical path is the traceback recurrence at PE32/36/45/64
(`impl/prescale_worst_setup.rpt`): URAM read → byte select → digit decode (MUXF7/F8) → next-address subtract →
URAM ADDR, 11 logic levels and 3.94–4.10 ns. bin's equivalent path is 3.37 ns. See
[e3_fmax_vs_pe](plots/e3_fmax_vs_pe.png).
- Decode-first (`TB_R3_DECODE_ALL` + `TB_SPEC_NEXT`) shortens the path to 7–8 levels: PE36 220 → **234 MHz** (bin 253),
  PE45 217 → 221. The traceback path is still critical, so the recovery is partial.
- Speculative next-address alone does nothing for r3 (222) and costs bin 5–6 MHz.

At L256 (PE60/65/128 NB1 and every L256 multi-block build), all three designs are limited by the wavefront
(score) path, so r3 loses nothing there. **At L2048 this is reversed: every build, bin and perpe included, is limited
by the traceback loop** (URAM read → select/[decode] → next-address → URAM), as is r3 at L1024 (critical-path
breakdown in [notes/fmax/ANALYSIS.md](notes/fmax/ANALYSIS.md)). r3's extra cost on that loop is ~1.3 ns of
decode/select (bin 143 vs r3 136 MHz at 432 URAM). From 432 to 540 URAM, both designs' two long routes on the loop
grow from ~1.9 ns to ~5 ns (bin 143→114, r3 136→96 MHz), so most of the max-fit clock collapse is shared. At PE64 NB1, r3 is still TB-limited, at 224 MHz, but bin's wavefront path closed lower (206 MHz). These are single-seed P&R results; differences of ≲5 %
between designs limited by the same path are placement noise.

**Throughput: no per-cycle difference anywhere except E6.** Every iso-frequency pair agrees within 0.3 %
(PE32 @223, PE36 @220, PE45 @217, PE60 @239, PE64 @206, PE65 @211, PE128 @186, PE64 NB4 @185, and at L2048
PE128 NB1 @149 and @119, L1024 16 blocks @155). Traceback reads stay at II=1, and the decode adds no
cycles.

## 3. Long tiles (E4): where traceback memory binds

**Setting.** Global linear NW on 1–2 kb tiles is the GACT/Darwin-style way to align long ONT/PacBio reads. The TB
store grows as L²: (L/PE)·(L+PE−1) words of PE pointers.
- **Word width:** at PE128 bin's word is 256 b and r3's is 205 b (41 groups of 5 trits).
- **Depth:** at L2048 a block needs 34,800 words, so the store fills URAM.
- **Widths in DP-HLS:** the stock 16-bit fixed score with 12 integer bits wraps past ±2048, and the index type
  overflows at 34,800. `-DLONG_TILE` widens both, identically for all three designs (DESIGN.md, PROGRESS.md).
  Without it, 6 of 15 edge pairs at L2048 mismatch.

**Memory per block, post-route** ([results/mem_check.json](results/mem_check.json)):

| L | perpe | bin | r3 | model |
|---|---|---|---|---|
| 2048 | 512 RAMB36 | **36 URAM** | **27 URAM** | 320 BRAM-eq / 36 / 27 |
| 1024 | — | 12 URAM | 9 URAM | — / 12 / 9 |

The HLS report estimates 64 URAM for both; Vivado tiles the 72-b columns 9 deep, as modelled.

The L1024 row comes from whole-design URAM: 192 = 16 × 12 and 144 = 16 × 9. There is no NB1 trio at L1024, so the main
table shows "n/a" there.

**Iso-memory pair: bin NB4 NK3 (12 blocks) vs r3 NB4 NK4 (16 blocks), both 432 URAM (79 % of the 544 user-region sites).**
Old host, pre-cut; bin 12 blocks was not re-measured with the event loop. W is the median board power.

| | blocks | MHz | LUT | aln/s | @135 MHz | W | aln/J |
|---|---|---|---|---|---|---|---|
| bin | 12 | 142 | 217k (25 %) | 31,749 | 31,036 | 18.78 | 1,701 |
| r3 | 16 | 135 | 289k (33 %) | 41,174 | 41,174 | 19.68 | 2,042 |
| r3/bin | 1.33 | 0.95 | | **+29.7 %** | **+32.7 %** | +4.8 % | **+20 %** |

The +29.7 % is the most favourable of seven old-host paired measurements of these bitstreams; their paired median is
**+26.3 % (range +19.1 … +32.8 %)** (audit B1, table 1). Above the pre-run baseline the aln/J gain is only +2.4 %:
both are N_B=4 layouts, and r3's extra blocks cost dynamic power in proportion (audit B2, table 2).

- **Per-cycle work is identical.** NB1 at L2048: bin re-stamped to 149 MHz gives 2,816 aln/s against r3's 2,815.
  At 119 MHz perpe, bin and r3 all give 2,244. The whole gain is block count.
- **Per-block time:** 52k cycles per 2048×2048 alignment (34.8k wavefront + ~2.8k traceback (mean path 2,764 steps) + ~14.9k I/O, init and per-chunk setup). The
  blocks within a CU run in parallel: NB4 at one CU takes the same 52k cycles per call.
- **Fixed-cycle cuts (HLS only, 2026-10-13, `dphls_fast/`, notes/fast/RESULTS.md).** Removing the init loops,
  the two 128-cycle per-chunk loops, the full-length TB output copy and the byte-wide input copy takes a 2048×2048
  alignment from 50.4k to 38.3–38.6k csynth cycles (r3 NB4 50,457 → 38,616; bin NB2 50,441 → 38,397), the same for
  every scheme. Bit-exact in C-sim (553 runs, byte-identical to `dphls`). HLS clock estimate and URAM unchanged.
  If the routed clocks hold: r3 16 blocks ~53k, bin 14 blocks ~47k aln/s (+28–29 % each); **the r3/bin ratio does
  not change**, since the cut is the same per block. **Since built and measured on hardware (§3c):** at TB II=1 the
  cut builds give r3 16 blocks 52.2k vs bin 14 blocks 47.4k (event loop), and with TB_II=2 the ratio does change,
  because II=2 lets r3's 20-block shape close (§0).
- **The binding resource is URAM.** r3 at 16 blocks uses 33 % of LUTs. The U50 shell leaves **544** URAM sites
  in the user region (not 640), so bin fits at most 15 blocks (540) and r3 20 (540).
- **Max-fit, first attempt:**
  - bin NB4 NK4 (16 blocks, 576 URAM) fails DRC: 576 > 544 sites.
  - r3 NB4 NK5 (20 blocks, 540 URAM) routes, but only at **95 MHz**, giving 29.4k aln/s. That is below its own
    16-block 41.2k. Bit-exact.
  - The critical path is r3's traceback recurrence inside one block (URAM read → decode → next address →
    URAM), at 10 ns with 73 % routing. With URAM 99 % full, a block's 27 URAMs are spread across distant columns.
  - So at full URAM, the gain in block count is lost to clock.
- **Max-fit, second attempt (results):**
  - r3 NB4 NK5 `_spec` (decode-first + speculative next address): **97 MHz**, 29,965 aln/s (vs 95 MHz, 29,402).
    Bit-exact. The decoder fix that helped at NB1 buys nothing at 99 % URAM: the loss there is placement/routing.
  - r3 NB4 NK5 `_ii2` (2026-10-13; traceback loop II=2 + URAM read latency 2, HLS II=2 confirmed, the probe from
    notes/fmax item 5): **125 MHz**, [39,707](results/gl_r3_pe128_nb4_nk5_L2048_ii2__full_n20000_s3_tput.json) aln/s, 2,063 aln/J, bit-exact. The
    relaxed recurrence buys +30 MHz and +35 % over the II=1 20-block build, but it closes below the ~140 MHz
    break-even from the model, so it does not beat r3 16 blocks (41.2k). Delivery η = 0.87 of 20 × 125.4 MHz /
    55.2k cycles (II=1 NK5: 0.81).
  - bin NB3 NK5 (15 blocks, 540 URAM): **114 MHz** (down from 142 at 432 URAM), so the clock loss at full URAM is
    not r3-specific. Throughput is invalid: 5,605 aln/s (pwr run 7,368), bit-exact but ~5× slow per call.
    **Fixed by I/O padding (2026-10-13, notes/pad/RESULTS.md):** `dphls_pad/` adds `N_B_IO` (power-of-two I/O lane
    count ≥ N_B; pad lanes ignored on input, written 0 on output), packed as `ap_uint<8·N_B_IO>` rows so HLS cannot
    drop the pad loads. Ports widen to 512 b; csim and hardware bit-exact. bin NB3→4 × NK5: 120 MHz,
    [32,499](results/gl_bin_pe128_nb3_nk5_L2048_pad4__full_n20000_s3_tput.json) aln/s (55.4k cycles/aln, same as NB2NK7; 39.5k if it had closed at 146). bin NB5→8 × NK3: 68.6 MHz,
    17,318 aln/s; one block's TB loop is split across the two SLRs (14 ns path, 84 % routing). SLR0 holds exactly 272
    URAM in every 540-URAM build, so 7 bin blocks of 36 fit per SLR and a 15th must straddle (inferred). bin's
    chip-max stays 14 blocks, 37.0k.
    Cause, from the HLS interface report: with N_B=3 the `char_t[L][N_B]` I/O arrays get **no m_axi widening and
    no bursts** (querys/references/tb_streams "Fail", 6,144 + 6,144 + 12,288 byte-wide beats per call), where
    N_B=4 widens to 512 b. The same report shows N_B=10 widening only ×2. This makes the NB10 collapse (§4) a
    non-power-of-2 N_B I/O effect with a mechanism, not a guess.
  - Replacement: **bin NB2 NK7 (14 blocks, 504 URAM): 146 MHz, 37.0k aln/s** (old-host median; best rep in the same
    tput file 37.9k; event loop 38.9k), bit-exact. It closes faster than bin at 432 URAM (142) and is bin's best
    per-chip point. The 15-block bin with I/O padding was built and measured (above): 120 MHz, 32.5k, below 14 blocks.
  - bin PE256 NB4 NK3 (12 blocks): 97 MHz, 32.5k aln/s, bit-exact; the model's PE256 advantage is eaten by clock.
    r3 PE256 NB4 NK4 failed routing (19 node overlaps).
  - **Chip-max conclusion (pre-cut):** r3 best (16 blocks) vs bin best (14 blocks) = **+7.4 %** with the event-loop
    host (41,795 vs 38,914 sustained; 175.3 vs 163.2 GCUPS, 2,122 vs 1,711 aln/J, 8.90 vs 7.18 GCUPS/W). The old-host +11 % (41.2k vs 37.0k) was the most favourable of seven paired
    measurements (paired median +5.9 %, range +3.7 … +11.2 %; §0e).

**Pre-registered predictions vs measured** (PROGRESS.md, 2026-10-11):
- **Ratio:** +33 % predicted; measured +29.7 % native and +32.7 % iso. Confirmed, but at the top of the range: the
  paired median over seven old-host measurements is +26.3 % (+19.1 … +32.8 %).
- **Absolute:** 48k / 64k aln/s predicted; measured 31.7k / 41.2k. The prediction assumed 45k cycles per alignment
  at 180 MHz; the builds closed at 142/135 MHz and take 52k cycles.
- **L1024 no gain:** confirmed. bin 147.3k @177 vs r3 133.0k @155 (−9.7 % throughput; the Fmax ratio is −12.4 %); 133.1k vs 133.0k at
  155 MHz.
- **Launch ceiling gone:** confirmed. 900–1,500 calls/s per CU, far below ~118k card-wide.
- **perpe fits ~4 blocks:** wrong. It fits 2 (512 RAMB36 per block, against the 320 the model predicts).

## 3a. Known biases and the end metric

**What favours r3 in §3:**
1. **PE128 was picked because r3 crosses a URAM column boundary there** (PROGRESS.md says so).
   - The structural limit is 1.6 / 2.0 b/cell, i.e. **+25 %** blocks.
   - The measured +33 % includes bin's padding: 256 b in 4×72 = 288 b (11 % waste), against r3's 205 b in 216 b (4 %).
   - At PE64 (L2048) both need 34 URAM per block, so the gain is zero.
   - DP-HLS forces L % PE = 0, so at L=2048 only power-of-2 PE are possible, and bin pads 11 % at all of
     128/256/512. With a free tile size (e.g. L=2160, PE108, a 216-b word in 3 full columns) the gain would be
     ~+25 %.
2. **Bin was not tuned for GCUPS.**
   - TB memory per block is ~L² × bits, independent of PE, while cycles per alignment fall as PE grows.
   - Model at the 544-URAM limit:
     - bin PE128: 15 blocks = 1,920 PEs.
     - bin PE256: 13 blocks = 3,328 PEs.
     - r3 PE128: 20 blocks = 2,560 PEs.
   - With the measured ~17k-cycle fixed per-alignment cost, bin PE256 × 12 projects to ~10–15 % above the r3
     headline configuration.
   - **Tested, refuted:** bin PE256 12 blocks closes at 97 MHz → 32.5k aln/s, no better than bin PE128 12 blocks
     (31.7k). r3 PE256 16 blocks failed routing. NB1: bin = r3 = 4,262 aln/s, identical to 5 digits at 154 vs 152 MHz,
     which is unexplained (open), so it is weak evidence. PE256 is bad for both on the U50.
3. **Iso-memory at 432 URAM is not chip-max.** Pre-cut chip-max (§3): r3 16 blocks vs bin 14 blocks is +7.4 % with
   the event-loop host (old host +5.9 % paired median, +11 % committed), not +30 %. Post-cut it is +21.6 % (§0).
4. **Topology asymmetry in bin's favour — tested, no change.** bin's best point came from a topology change (N_B=2 ×
   7 CUs closed at 146 MHz, above N_B=4 × 3 CUs at 142 with fewer blocks), and r3 was never tried at N_B=2. The
   symmetric builds are r3 NB2 × NK8 (16 blocks, 432 URAM) and NB2 × NK9 (18 blocks, 486 URAM; 27 HBM ports).
   **Tested 2026-10-13, no change to the headline:** NB2×NK8 133 MHz, [38,168](results/gl_r3_pe128_nb2_nk8_L2048__full_n20000_s3_tput.json)
   aln/s; NB2×NK9 111 MHz, [35,823](results/gl_r3_pe128_nb2_nk9_L2048__full_n20000_s3_tput.json). Both bit-exact. N_B=2 does
   not raise r3's clock the way it raised bin's (r3 NB4×NK4 is 135 MHz), and 9 CUs costs 22 MHz. So the chip-max
   ratio compares each design's best measured topology. At matched N_B=2 the gap was +3 % pre-cut and is +8.7 %
   post-cut (r3 NB2×NK8 `fall` 50,646 vs bin NB2×NK7 `fall` 46,578, both old host). Single P&R seed throughout.
5. **The memory-bound regime is created by full-matrix NW at a 2,048-bp tile.** The tile size itself is a published
   one (GACT-X 1,920; §3b), but GACT-X bounds the computed area with Y-drop. Production long-read aligners use
   banded or X-drop fill (TB ∝ L × band) and/or smaller GACT-style tiles, where URAM does not bind (see below). The
   ~17k-cycle non-overlapped traceback is a DP-HLS inefficiency shared by both designs. Overlapping it
   (double-buffered TB) would double TB memory and favour r3; that is design-space context, not a result.

6. **The default scoring (2/−3/−1) is degenerate (found 2026-10-13, notes/ideation/IDEAS_2026-10-13.md).** With
   mismatch ≤ 2·gap a substitution never beats an insertion plus a deletion: mismatch cells are never DIAG and match
   cells are never UP (strict-compare tie rule), so global alignment reduces to LCS. The bin vs r3 comparison is
   unaffected (both store the same 3-way pointers), but at this scoring 1 bit per cell is enough (b = LEFT, else the
   base comparison picks DIAG/UP): 18 URAM per block at PE128 L2048. Proved and checked on ~1.12 billion cells; not
   built (IDEAS #8).
   **Re-run at 2/−3/−2 (2026-10-13, `scripts/run_hw_score.sh`, same bitstreams, penalties are a runtime argument).**
   The 2/−3/−2 oracle differs from the default on 98 % of the 10k mix pairs. Every run is 0 mismatches (mix 10k, edge,
   full 20k/100k):

   | build | aln/s 2/−3/−1 | aln/s 2/−3/−2 | W (mean) | aln/J 2/−3/−2 |
   |---|---|---|---|---|
   | r3 PE128 16 blocks (4×4) | 41,174 | [40,968](results/gl_r3_pe128_nb4_nk4_L2048__full_n20000_s3_tput_sc2_m3_m2.json) | 19.58 | 2,052 |
   | bin PE128 14 blocks (2×7) | 37,017 | [37,476](results/gl_bin_pe128_nb2_nk7_L2048__full_n20000_s3_tput_sc2_m3_m2.json) | 22.61 | 1,678 |
   | bin PE128 12 blocks (4×3) | 31,749 | [30,859](results/gl_bin_pe128_nb4_nk3_L2048__full_n20000_s3_tput_sc2_m3_m2.json) | 18.79 | 1,688 |
   | bin PE128 15 blocks padded (3→4×5) | 32,499 | [32,930](results/gl_bin_pe128_nb3_nk5_L2048_pad4__full_n20000_s3_tput_sc2_m3_m2.json) | 19.13 | 1,724 |
   | bin PE64 L256 32 blocks (8×4) | 940,334 | [940,564](results/gl_bin_pe64_nb8_nk4_L256__full_n100000_s3_tput_sc2_m3_m2.json) | 17.54 | 51,257 |
   | r3 PE64 L256 32 blocks (8×4) | 940,450 | [939,766](results/gl_r3_pe64_nb8_nk4_L256__full_n100000_s3_tput_sc2_m3_m2.json) | 17.41 | 51,546 |

   Chip-max r3/bin = +9.3 % (iso-memory +32.8 %), old host; short tiles still tie. The W column is the mean board
   power (aln/J uses the mean); §1's W column is the median. The changes against the default scoring are
   within the ±2–3 % run-to-run spread of multi-CU medians, as expected: fill time is data-independent and the
   traceback is ~5 % of cycles. The conclusions do not depend on the degenerate scoring.
7. **Single-seed P&R noise — probed with implementation strategies (2026-10-14).** Vivado has no seed setting
   used here, so the chip-max points were re-implemented with `Performance_Explore` (pexp) and `Performance_ExtraTimingOpt` (pxto),
   injected via `--vivado.prop run.impl_1.STRATEGY=…`. All six routed and are bit-exact (corr + edge + tput + pwr,
   0 mismatches). Routed kernel clocks (MHz):

   | design | default | pexp | pxto |
   |---|---|---|---|
   | r3 16 blocks (4×4) | 135.9 | 136.2 | **140.2** |
   | bin 14 blocks (2×7) | 146.3 | 146.3 | 146.3 |
   | bin 15 blocks (pad4, 3→4×5) | 120.0 | 119.5 | 124.0 |

   Throughput, back-to-back re-run of the six r3/bin builds (kernel aln/s, median of 5 / best rep):
   r3 default 37.8k / 41.4k, pexp 39.2k / 40.7k, pxto 40.3k / 43.1k; bin default 36.4k / 38.7k, pexp 36.5k / 37.8k,
   pxto 37.3k / 38.4k. node08 was noisier this session (±10 % rep-to-rep). Against their committed values, r3
   default read −8.3 % (37,768 vs 41,174) and bin default −1.6 % (36,412 vs 37,017), so only r3 dropped, and medians
   compare only within this batch. Within it, **default vs default is +3.7 %** (median); best r3 vs best bin is +8 %
   (median, pxto vs pxto) and +11.3 % (best rep, 43,061 vs 38,700). The extra effort lifted r3's clock by 3 % (one
   build per strategy) and left bin's unchanged; bin 15 blocks stays below bin 14 blocks under every strategy. This is
   three strategies per design, n = 1 each, so it bounds placement luck only loosely. The strategy used is not
   recorded in `build_params.txt` (PROGRESS.md records it from the scratch `_vivado_impl_props.tcl`). Raw files:
   `results/rerun_strat/`, `results/*_pexp_*`, `results/*_pxto_*`.

**Added after the 2026-10-15 audit (these apply to §0 and §3c–§3d as well as §3):**

8. **Host and replicate choice (audit B1; fixed).** The committed pre-cut +11 % was the highest of seven paired
   old-host measurements of the same bitstreams (tput, pwr-run pass, 60 s sustained, diag, strategy re-run, two at
   2/−3/−2): paired median +5.9 % (+3.7 … +11.2 %). Much of the spread is the old host's per-CU issue jitter (§0a),
   which penalised bin's 7 CUs: with the event loop bin pre-cut gains +5.1 % and r3 +1.5 % over their committed
   medians. The event-loop re-measure gives +7.4 %, with ≤ 0.2 % rep spread. All §0 ratios use it.
9. **aln/J follows CU count and baseline power, not packing (audit B2).** Loaded-idle board power is 16.6–17.4 W for
   the N_B=4 r3 layouts (4–5 CUs) and 19.6–19.9 W for bin's N_B=2 layouts (7 CUs). Above that baseline, r3 vs bin is
   +1.6 % (headline), −5.9 % (TB II=1 post-cut) and +4.5 % (pre-cut); the total-aln/J gains (+22 … +31 %) are nearly all
   idle power. The old `power_w_pre_median` window included xclbin load and one pass; the event-loop runs add a clean
   20 s loaded-idle window, which agrees with it within 0.14 W.
10. **TB_II=2 and clock search were asymmetric (audit B5).** r3 got three II=2 builds (pre-cut, `fall_ii2`,
   `fall_ii2_pxto`); bin got one (`fall_ii2` at NB2×NK7), never at NB4×NK3 or the 15-block pad4 shape. The 15-block
   bound in §0 assumes 172 MHz at 540 URAM, which is generous (pad4 closed at 120 MHz at II=1), so the gap is probably
   small. The TB II=1 post-cut ratio (+10.1 %) rests on bin `fall` at 136 MHz, 10 MHz below the same shape pre-cut
   (146) on one seed. Scaled to 146 MHz, bin `fall` would give about 50.9k (event loop) and the ratio would be about
   +2.6 % (+3.6 % on the old-host numbers), so the II=1 ratio is inside single-seed noise.
11. **Liveness pruning is not r3 (audit B4).** LP-Bp is a separate storage technique (IDEAS #9); bin + LP was never
   built. Of the affine +18.7 %, r3 accounts for +14.2 % (r3 8 vs bin 7) and LP for +4.0 % on top. On the mix set,
   LP with the overlapped fallback is 2.2 % below r3 8 (§3d).
12. **Workload (audit B6).** Every throughput headline set is 20k random, unrelated full-length pairs
   (`tools/nw_ref.py`, the same pattern in `affine_ref`/`tp_ref`). For global linear fill time is data-independent, so
   this is mostly harmless. Traceback length (mean 2,764 steps), LP liveness and LP overflow are data-dependent; the
   "realistic" LP sets are the 5,000 pbsim-like pairs inside mix and the 2,000 repeat pairs.
13. **"Bit-exact everywhere", with three qualifiers (audit C1).** No result file has `mismatches` > 0, and every
   best-design entry has `pairs_checked` > 0 on corr, edge, tput and pwr. But:
   - two-piece asm5 sets exclude 56 stream-overflow pairs per build campaign from the oracle check (bin and sep
     outputs are line-identical on them);
   - LP exactness relies on the host CPU fallback for 0.67 % (mix), 2.4 % (affedge) and 8.8 % (adv) of pairs;
   - the global-linear L≥1024 edge set is **15 distinct pairs** (files are named `edge_n2000`, `pairs_checked` 15), and
     mix repeats those 15 about 1,000 times. There is no randomised adversarial set at L2048 for global linear, whereas
     affine has affedge (1,000) and two-piece has tpedge and tpadv.

**Not biased:**
- Same source tree for all three designs.
- Bit-exact everywhere (qualifiers in item 13).
- Native *and* iso-clock both reported; native penalises r3's lower clock.
- Inflight fix and LONG_TILE applied identically to all three.
- Same seeds and inputs.
- Predictions pre-registered.
- r3's 95 MHz max-fit failure reported.
- Single-seed P&R noise probed with two extra strategies (item 7); every chip point is still n = 1 P&R, and no
  confidence intervals are given anywhere.
- Host issue jitter removed for every L2048 chip pair (item 8, §0a).

**Tile size and reads/s.** In GACT-style tiling a long read is aligned as a chain of T×T tiles, each overlapping
the last by O. Tiles per read = ⌈(N − O) / (T − O)⌉ (whole tiles; the last is partial), and each tile costs up to T²
cells. Tile counts and the range (all tiles full size … last tile weighted by its size) come from the E5 driver
(`tools/tile_driver.py`, [notes/e5/RESULTS.md](notes/e5/RESULTS.md)). Smaller tiles do far fewer cells
per read, so a design with fewer GCUPS can align reads faster. Measured best tiles/s per size, converted to 10-kb
reads with O = 128:

| Tile T | best design measured | tiles/s | tiles per 10-kb read | 10-kb reads/s | memory binds? |
|---|---|---|---|---|---|
| 256 | bin PE64, 64 blocks (r3 did not route; r3 32 blocks 940k) | 1,609,980 | 78.3 | **20.6k** | no |
| 1024 | bin PE128, 16 blocks (r3 133.0k) | 147,282 | 12.0 | 12.3–13.3k | no |
| 2048, pre-cut, old host | r3 PE128, 16 blocks (bin best, 14 blocks: 37,017 → 6.2–7.3k) | 41,174 | 6.0 | 6.9–8.1k | yes |
| 2048, post-cut, event loop (projection, not run on E5) | r3 PE128, 20 blocks, TB_II=2 (bin 14 blocks: 55,847 → 9.4–11.0k) | 67,915 | 6.0 | ≈ 11.4–13.4k | yes |

- **256-bp tiles are 1.5–1.8× faster per read than r3's best post-cut 2,048-bp configuration** (2.5–3.0× against the
  pre-cut one). The 256-bp row is pre-cut and old-host; with the cuts at 64 blocks the clock collapses (bin 86, r3 51 MHz), so the
  pre-cut bin 64-block point (1.68M aln/s, event-loop) stays the best 256-bp design (superseded 2026-11-02: 3.16M aln/s, 207.3 GCUPS, 132,370 aln/J at 48 blocks with multi-batch calls; notes/plan_runs/P1.md). With 3.16M tiles/s the
  256-bp row would be ≈ 40k 10-kb reads/s before driver overheads (not run on E5). The pre-cut 2048 row previously used bin's 12-block iso-memory point
  (31.7k) as the bin reference; bin's best is 14 blocks.
- **E5 on hardware (O=128, `tools/tile_driver.py` + `scripts/run_e5.sh`, every tile checked vs the oracle):**

  | build | reads | tiles | mismatches | 10-kb reads/s (kernel) | tiles/s |
  |---|---|---|---|---|---|
  | bin PE64 L256, 32 blocks | 16,384 | 1,281,051 | 0 | [11,406](results/e5_gl_bin_pe64_nb8_nk4_L256__n16384_O128_s5.json) | 892k |
  | r3 PE64 L256, 32 blocks | 16,384 | 1,281,051 | 0 | [11,400](results/e5_gl_r3_pe64_nb8_nk4_L256__n16384_O128_s5.json) | 891k |
  | bin PE64 L256, 64 blocks (NB16; r3 NB16 did not route) | 16,384 | 1,281,051 | 0 | [17,278](results/e5_gl_bin_pe64_nb16_nk4_L256__n16384_O128_s5.json) | 1.35M |
  | bin PE128 L2048, 12 blocks | 4,096 | 24,576 | 0 | [5,623](results/e5_gl_bin_pe128_nb4_nk3_L2048__n4096_O128_s5.json) | 33.7k |
  | bin PE128 L2048, 14 blocks | 4,096 | 24,576 | 0 | [5,689](results/e5_gl_bin_pe128_nb2_nk7_L2048__n4096_O128_s5.json) | 34.1k |
  | r3 PE128 L2048, 16 blocks | 4,096 | 24,576 | 0 | [7,127](results/e5_gl_r3_pe128_nb4_nk4_L2048__n4096_O128_s5.json) | 42.8k |

  bin 14 blocks reaches only 34.1k tiles/s here vs 37.0k on the flat benchmark: each round is one batch of ≤4,096
  tiles spread over 7 CUs, so per-round start/finish skew costs more CUs more. r3/bin-best on E5 is +25 %, larger
  than the flat pre-cut ratio (+7.4 % event loop, +11 % old host) for that reason; the flat number is the fairer one. A first run used the host default of 4
  runs in flight (the §9 starvation bug) and is kept in results/diag/e5_inflight4/; it also hit one host abort
  (SIGABRT, bin L256, round 72) that did not recur.
  bin's 64-block build is the fastest way through 10-kb reads measured: 17.3k reads/s, 1.51× the 32-block
  builds (flat benchmark: 1.71×; predicted ~20k). r3 has no 64-block point because its NB16 build did not route.
- **E5 quality/correctness (csim):** tiled alignment is bit-exact vs the per-tile oracle for bin
  and r3 (14,221 tiles at L256, 1,008 at L2048 LONG_TILE; 0 mismatches). Against full 10-kb NW, 5–30 % mixed
  error loses nothing at any T, but 20–100 bp indels cost T=256 a median 9.8 % of score (T=512 0.2 %, T≥1024 0),
  and 50–400 bp indels need T=2048. So the fast small tile is only safe for reads without long indels.
- 256-bp tiles are still capped by kernel launch rate. A kernel that loops over many tiles per call would raise
  them further, for every design equally.
- **Caveats:**
  - Within one read the tiles are sequential (each starts where the previous traceback ended), so parallelism is
    across reads.
  - Smaller tiles tolerate long indels less well. GACT reports near-optimal accuracy at T=320, O=128.
  - Overlap at T=256 costs 50 %. The O=128 choice is an assumption, not tuned.
- **Conclusion for the end metric:** where tiles are small enough to be fastest, traceback memory does not bind
  and radix-3 gives no throughput gain. r3 helps only when large tiles are required (accuracy on divergent reads,
  or whole-sequence global alignment of 1–2 kb), or when on-chip memory is shared with other work.

## 3b. What tile sizes and metrics others use

This comes from the papers themselves; the quoted values are from their text. It is not a full survey.

| Work | Use | Tile / length | TB memory | Pointer bits | Metric reported |
|---|---|---|---|---|---|
| Darwin / GACT (Turakhia et al., ASPLOS'18) | long-read assembly (PacBio/ONT) | **T = 300** (Tmax 512); 1 kb, 10 kb reads | 128 KB per array, 64 PEs | 4 (affine) | alignments/s, speedup vs BWA-MEM/GraphMap, score loss |
| Darwin-WGA / GACT-X (Turakhia et al., HPCA'19) | whole-genome cross-species | **Tₑ = 1,920**, O = 128, Y-drop 9,430; BSW filter T = 320 | 1 MB per array (64 PE × 16 KB) | 4 (affine) | base-pairs aligned/s, tiles/s, sensitivity |
| GACT-X in minimap2 on AWS F1 (Appl. Sci. 2023) | long-read mapping | tiles 1,000–8,000 tested; **peak at 4,000**, then worse, "suspected BRAM saturation" from direction-pointer storage | BRAM | 4 | speedup |
| TALCO (Turakhia lab, HPCA'24) | long reads, 10–100 kb | X-drop X = 100; WFA-Adapt Wdiff 50 | 128 KB per array, 32 arrays × 32 PEs | 4 | alignments/s, throughput/W, memory footprint |
| DP-HLS (Cao et al., HPCA'26) | 15 kernels | short kernels truncated to **256 bp**; long reads (PBSIM2 10 kb) via GACT tiling | — | 2 (linear) to 4+ | **alignments/s**, from co-simulation cycles × Fmax × blocks; iso-cost vs CPU/GPU |
| CUDASW++ 4.0, GASAL2 (GPU baselines in DP-HLS) | protein / short DNA | — | — | — | **GCUPS** (CUDASW++ with traceback off) |
| minimap2 (software) | long-read mapping | band −r 500, Z-drop 400 | — | — | wall-clock |

**What this means for this study:**
- **GCUPS** is the standard in GPU and score-only Smith-Waterman work. Traceback accelerators (Darwin, GACT-X, TALCO,
  DP-HLS) report **alignments/s or bp aligned/s**, plus speedup, throughput/W and memory footprint. Those metrics
  capture tile size and overlap overhead, which GCUPS does not. For comparing designs at a *fixed* tile size,
  GCUPS and aln/s give the same ratio.
- **Our L2048 tile is not arbitrary.** GACT-X uses 1,920 and GACT 2,048 at 2 MB. Darwin-WGA shows that traceback
  memory is the knob limiting tile size, and with it throughput and alignment quality: at 1 MB, GACT gives 0.66×
  the throughput and 0.56× the matching bp of GACT-X. The minimap2 F1 port peaks at 4 kb tiles, limited by pointer
  BRAM. **That is the regime where radix-3 packing applies.**
- **For long-read assembly, tiles are small** (T = 300). There memory does not bind, and §3a's reads/s comparison
  applies: no r3 gain.
- **Pointer width caveat.** All these accelerators use **affine** gaps with 4-bit pointers. Radix-3 here packs
  3-way linear-gap pointers, 2 → 1.6 b. For affine, the analogous trick is mixed-radix packing of the 3×2×2 state
  (IDEAS.md #4). It has since been built at chip level: affine r3 8 blocks vs bin 7 is +14.2 % aln/s, and two-piece
  sep 5 blocks with TB_II=2 vs bin 4 is +13.6 % (§3d), both with the event-loop host.

**Where r3 applies, by DP-HLS kernel** (pointer types in `third_party/DP-HLS/kernels/*/params.h`):

| Kernel family | Pointer states | Stored | r3 / mixed-radix saving |
|---|---|---|---|
| Global linear (NW), semi-global, overlap, banded global linear, DTW/sDTW, profile | 3 (diag/up/left; `TB_PH` is an unused placeholder) | 2 b | **−20 % (r3 applies directly)** |
| Local linear (SW) | 4 (diag/up/left/**END**) | 2 b | none as is; **−20 % if END is dropped**: **origin tracking now bit-exact vs stock DP-HLS** (49,900 pairs csim; hardware NB1 and bin 12 blocks 0 mismatches). r3 16 blocks failed routing on LUT: SW is LUT-bound at PE128 L2048 (§10 item 7). Chip scale (2026-10-17): r3 + origin 10 blocks 31,689 vs bin + END 12 blocks 39,282 aln/s, **0.81×** |
| Global/local affine (Gotoh), protein local affine, Viterbi | 3 × 2 × 2 = 12 (+ stop for local) | 4 b | −12.5 % URAM at PE128 L2048 on hardware (72 → 63 per block), −7 % clock at NB1; at chip level **+14.2 % aln/s** (r3 8 vs bin 7 blocks, 504 URAM each, event-loop host), because bin also lost clock at chip level (141 → 114 MHz); +18.7 % with LP (§3d) |
| Two-piece affine (minimap2-style) | 80 encoded, 39 reachable | 7 b | URAM 117 → 90 per block with the separable (sep) layout; chip level **+13.6 % aln/s**, +6.9 % aln/J (sep 5 blocks TB_II=2 vs bin 4, event-loop host; §3d) |

NW and SW are still the standard algorithms in parasail, SSW, EMBOSS needle/water, BWA-MEM, Bowtie2 and CUDASW++.
Production use is overwhelmingly with **affine** gaps, though, where the per-block URAM saving is smaller (−12.5 % for
Gotoh vs −25 % for linear) but still turns into one more block per chip.

Sources:
- [Darwin (bioRxiv)](https://www.biorxiv.org/content/biorxiv/early/2017/01/15/092171.full.pdf)
- [Darwin-WGA](http://public.gi.ucsc.edu/~yatisht/files/darwin-wga.pdf)
- [GACT-X in minimap2](https://doi.org/10.3390/app13074385) (abstract only; the full text was not accessible)
- [TALCO](https://escholarship.org/content/qt2b23v24q/qt2b23v24q.pdf)
- [DP-HLS](https://arxiv.org/html/2411.03398)
- [minimap2 man page](https://manpages.debian.org/testing/minimap2/minimap2.1.en.html)

## 3c. Fixed-cycle cuts on hardware (2026-10-14, notes/fast/RESULTS.md, notes/fast/HW_RESULTS.md)

`dphls_fast/` removes the init loops, the two 128-cycle per-chunk loops, the full-length TB output copy (TB output
now stops at the longest path and leaves as 512-bit beats) and the byte-wide input copy (`FAST_IO`, block-major
512-bit inputs, new host `host_gl_fast.cpp`). HLS: 50.4k → 38.4–38.6k cycles per 2048² alignment; hardware
40.5–43.2k cycles per call. All nine builds: 0 mismatches on corr (mix 10k), edge, tput and pwr sets.

**First campaign, old per-CU-thread host (2026-10-14; history, superseded by the event-loop table below).** W is the
median board power; aln/J uses the mean.

| build | MHz | URAM | kernel aln/s (pre-cut) | e2e aln/s | W | aln/J |
|---|---|---|---|---|---|---|
| **r3 NB4×NK5 TB II=2** | 146 | 540 | **67,601** (39,707) | 63,796 | 22.5 | **2,979** |
| r3 NB4×NK5 TB II=2, pxto strategy | 149 | 540 | 67,490 | 63,877 | 22.4 | 2,986 |
| r3 NB4×NK4 | 131 | 432 | 51,811 (41,174) | 50,051 | 20.8 | 2,496 |
| r3 NB2×NK8 | 133 | 432 | 50,646 (38,168) | 49,325 | 23.5 | 2,191 |
| r3 NB4×NK4, no FAST_IO | 124 | 432 | 39,607 | 39,954 | 19.9 | 2,141 |
| **bin NB2×NK7 TB II=2** | 172 | 504 | **55,260** | 52,313 | 24.0 | 2,281 |
| bin NB2×NK7 | 136 | 504 | 46,578 (37,017) | 45,017 | 23.0 | 2,034 |
| bin NB4×NK3 | 148 | 432 | 43,746 (31,749) | 42,009 | 19.7 | 2,220 |
| bin NB2×NK7, no FAST_IO | 138 | 504 | 42,683 | 39,860 | 22.7 | 1,855 |

**Event-loop re-measure (job 107553, 2026-10-15, notes/fast/HW_RESULTS.md §6).** Same xclbins, one job, back to
back, `host_gl_fast_evloop` / `host_gl_evloop`, 11 timed passes, 20 s loaded-idle window, 60 s sustained. 0 mismatches
on corr, edge, tput and pwr for every build; the old-host outputs are byte-identical. W is the mean.

| build | MHz | blocks (CUs) | kernel aln/s median (11 passes) | sustained 60 s | GCUPS | W | loaded idle W | aln/J | GCUPS/W | aln/J above idle |
|---|---|---|---|---|---|---|---|---|---|---|
| **r3 NB4×NK5 TB II=2** | 146 | 20 (5) | [67,931](results/gl_r3_pe128_nb4_nk5_L2048_fall_ii2__full_n20000_s3_tput_ev.json) | [67,915](results/gl_r3_pe128_nb4_nk5_L2048_fall_ii2__full_n20000_s3_pwr_ev.json) | 284.9 | 22.42 | 17.40 | **3,029** | **12.71** | 13,530 |
| **bin NB2×NK7 TB II=2** | 172 | 14 (7) | [55,857](results/gl_bin_pe128_nb2_nk7_L2048_fall_ii2__full_n20000_s3_tput_ev.json) | [55,847](results/gl_bin_pe128_nb2_nk7_L2048_fall_ii2__full_n20000_s3_pwr_ev.json) | 234.3 | 24.11 | 19.92 | 2,316 | 9.72 | 13,324 |
| r3 NB4×NK4 | 131 | 16 (4) | [52,246](results/gl_r3_pe128_nb4_nk4_L2048_fall__full_n20000_s3_tput_ev.json) | 52,250 | 219.1 | 20.73 | 16.63 | 2,521 | 10.57 | 12,748 |
| bin NB2×NK7 | 136 | 14 (7) | [47,439](results/gl_bin_pe128_nb2_nk7_L2048_fall__full_n20000_s3_tput_ev.json) | 47,450 | 199.0 | 23.06 | 19.55 | 2,058 | 8.63 | 13,544 |
| r3 NB4×NK4 pre-cut | 135 | 16 (4) | [41,800](results/gl_r3_pe128_nb4_nk4_L2048__full_n20000_s3_tput_ev.json) | 41,795 | 175.3 | 19.69 | 16.55 | 2,122 | 8.90 | 13,304 |
| bin NB2×NK7 pre-cut | 146 | 14 (7) | [38,919](results/gl_bin_pe128_nb2_nk7_L2048__full_n20000_s3_tput_ev.json) | 38,914 | 163.2 | 22.74 | 19.69 | 1,711 | 7.18 | 12,733 |
| stock perpe NB1×NK2 (job 107629) | 118 | 2 (2) | [4,476](results/gl_perpe_pe128_nb1_nk2_L2048_stock__full_n20000_s3_tput_ev.json) | 4,476 | 18.8 | 15.74 | 14.78 | 284 | 1.19 | 4,642 |

| r3 / bin | kernel | sustained | aln/J | aln/J above idle | old host (committed) kernel / aln/J |
|---|---|---|---|---|---|
| headline, TB_II=2 (20 vs 14 blocks) | **+21.6 %** | **+21.6 %** | +30.8 % | +1.6 % | +22.3 % / +30.6 % |
| TB II=1 post-cut (16 vs 14) | +10.1 % | +10.1 % | +22.5 % | −5.9 % | +11.2 % / +22.7 % |
| pre-cut chip-max (16 vs 14) | +7.4 % | +7.4 % | +24.1 % | +4.5 % | +11.2 % / +24.8 % |

- The reverse-order replicate at the end of the job gives r3 67,922 and bin 55,841 (within 0.03 %).
- In the same session the old host gives +23.4 % kernel and +22.1 % sustained on the headline pair: it favoured r3
  slightly, because bin's 7 CUs lost more (−2.1 % vs −0.7 % median).
- With the fixed cost gone, the traceback is a bigger share, but the II=2 loop raises the clock enough to win for
  both designs; r3 gains more because II=2 is what lets 20 blocks (540 URAM, 99 % fill) close at 146 MHz. The cuts +
  II=2 are worth +62.5 % to r3 (41,795 → 67,915) and +43.5 % to bin (38,914 → 55,847).
- Without `FAST_IO` the builds run 3–8k cycles per call above HLS (cause not found); r3 loses most. Use FAST_IO.
- **Seed sensitivity.** Single P&R run per point; clocks move ±10 MHz between seeds/strategies (§3a item 7). Assuming
  throughput ∝ clock (cycles per call are constant), ±10 MHz on one build moves the headline from +21.6 % to
  +13 … +30 %, and to +7 … +38 % if both builds move (audit A3; the earlier "±5–8 %" corresponded to ±5 MHz on one
  side only).
- bin's TB_II=2 was tried at one shape only (§3a item 10).

## 3d. Compression and r3-like packing beyond global linear (2026-10-14 … 2026-10-16)

notes/compression/RESULTS.md, notes/lp_affine/RESULTS.md, notes/lp_affine/CHIP_RESULTS.md, notes/twopiece/RESULTS.md,
notes/twopiece/HW_RESULTS.md; IDEAS #9.
- **Global linear:** r3 is at the 1.585 b floor; entropy/run-length/context codes and pooled ("shared write
  block") overflow do not beat it under worst-case sizing. Liveness pruning (~90 % of pointers are provably never
  read) gives 0.8–0.9 b/cell on average but makes the block LUT-bound, no per-chip gain at L2048.
- **Affine, liveness pruning (`dphls_lp_affine/`, TB_LP=1):** bit-exact in C-sim on 10,707 pairs (overflowing
  tiles recomputed on the host). OOC NB1: 51k LUT, 43 URAM (vs 63–72), r3-class clock. Projected +15–28 % per
  chip vs bin.
- **Affine at chip level on hardware (notes/lp_affine/CHIP_RESULTS.md §5), all NB1×NK, PE128 L2048, penalties
  2/−3/−2/−1, same event-loop host for all three (LP with the CPU fallback overlapped with the card), full 20k,
  sustained 60 s, 0 mismatches:**

  | design | blocks | MHz | URAM | sustained aln/s | GCUPS | W | aln/J | GCUPS/W |
  |---|---|---|---|---|---|---|---|---|
  | **r3 + LP** | 9 | 109 | 387 | [16,983](results/ga_r3_pe128_nb1_nk9_L2048_lp16k__full_n20000_s3_pwr_ovl.json) | 71.2 | 24.10 | 705 | 2.96 |
  | r3 | 8 | 112 | 504 | [16,327](results/ga_r3_pe128_nb1_nk8_L2048_chip__full_n20000_s3_pwr_ev.json) | 68.5 | 22.00 | **742** | **3.11** |
  | bin | 7 | 114 | 504 | [14,303](results/ga_bin_pe128_nb1_nk7_L2048_chip__full_n20000_s3_pwr_ev.json) | 60.0 | 21.60 | 662 | 2.78 |
  | stock perpe | 1 | 85 | 0 (657 RAMB36) | [1,598](results/ga_perpe_pe128_nb1_nk1_L2048_stock__full_n20000_s3_pwr_ev.json) | 6.7 | 14.86 | 108 | 0.45 |

  - **r3 8 vs bin 7: +14.2 %** aln/s, +12.1 % aln/J. This is the r3-attributable part.
  - **r3 + LP 9 vs bin 7: +18.7 %** aln/s, +6.5 % aln/J. LP adds **+4.0 %** over r3 8 (inside noise) and is 5 %
    lower in aln/J. **bin + LP was never built**, so LP's share is measured only on top of r3.
  - History: the first campaign (old per-CU-thread host for bin and r3, the LP host for LP) gave +14.9 % and
    **+24.0 %**. The +24 % was inflated by the host: bin and r3 lost 5–9 % to issue jitter, LP's host did not (§0a).
  - **Mix set** (10k, half pbsim-like, with 67 copies of one crafted overflow tile), event-loop host: kernel-only bin
    18,945, r3 21,763, LP 22,525 (+18.9 % vs bin). LP with the overlapped fallback: 21,276 (+12.3 % vs bin, **−2.2 %
    vs r3 8**), sustained 21,185, 914 aln/J. With the old serial fallback it was 16.3k (−12.3 % vs the old-host bin 18,589), so the sign
    of LP's gain depends on overlapping the fallback.
  - **LP overflow:** 0 % on full (random unrelated pairs) and repeat (2,000 pairs); 0.67 % on mix (all 67 are the
    crafted A×2048 vs C×2048 tile); 2.4 % on affedge; 8.8 % on adv. LP's exactness on those pairs relies on the host
    CPU fallback (fb-verify: 0 differences on 331 recomputed non-flagged pairs). Host CPU energy is not counted.
- **Two-piece affine (`dphls_tp/`):** stock kernel's HLS stall fixed; new oracle `tools/tp_ref.py`; only 39 of 80
  pointer states reachable. The packed 39-state code's decoder costs the clock (12.7 ns OOC); the separable layout
  (sep: r3 trits for the H source + 2 raw E/F bits) saves the same URAM (117 → 90) at no clock cost, projected +25 % at
  equal fill. NB1 on hardware: bin 111 MHz 2,070 aln/s vs sep 117 MHz 2,163 (+4.5 %).
- **Two-piece at chip level (notes/twopiece/HW_RESULTS.md §11c), PE128 L2048, map-ont 2/−4/−4/−2/−24/−1, same
  event-loop host for all four, full 20k, sustained 60 s, 0 mismatches:**

  | design | blocks | MHz | URAM | sustained aln/s | GCUPS | W | aln/J | GCUPS/W |
  |---|---|---|---|---|---|---|---|---|
  | **sep + TB_II=2** | 5 | 108 | 450 | [9,380](results/tp_r3_pe128_nb1_nk5_L2048_oh_sep_ii2__full_n20000_s3_pwr_ev.json) | 39.3 | 19.92 | **471** | **1.97** |
  | sep, II=1 | 5 | 96 | 450 | [8,902](results/tp_r3_pe128_nb1_nk5_L2048_oh_sep__full_n20000_s3_pwr_ev.json) | 37.3 | 19.44 | 458 | 1.92 |
  | bin, II=1 | 4 | 113 | 468 | [8,255](results/tp_bin_pe128_nb1_nk4_L2048_oh__full_n20000_s3_pwr_ev.json) | 34.6 | 18.75 | 440 | 1.85 |
  | bin + TB_II=2 | 4 | 118 | 468 | [8,221](results/tp_bin_pe128_nb1_nk4_L2048_oh_ii2__full_n20000_s3_pwr_ev.json) | 34.5 | 18.78 | 438 | 1.84 |

  - **Best with packing (sep 5 II=2) vs best without (bin 4 II=1): +13.6 % aln/s, +6.9 % aln/J.** sep at II=1 is
    +7.8 % (inside seed noise): sep's TB-loop path lost 18 % clock at 5 CUs (117 → 96 MHz, routing), and TB_II=2
    recovers 12 of the 21 MHz (+5.4 %). With II=2 the wavefront PE recurrence is critical on both; bin gains clock
    from II=2 (113 → 118 MHz) but not enough to pay for the extra traceback cycles (−0.4 %).
  - The streaming variant (no pass barrier) agrees within 0.1 %; delivered throughput equals the fastest-CU capacity
    measured earlier (9,383 and 8,257).
  - History (old per-CU-thread host on a shared node08): II=1 pair +6.6 % in the campaign and +2.3 % in the
    back-to-back rerun (aln/J +2.5 % / 0.0 %); sep II=2 vs bin II=1 +4.7 … +6.6 % sustained, +6.5 … +11.3 % median.
    The gap to capacity was the host's per-CU blocking threads (measured, §11a–b of HW_RESULTS): a quiet node or
    pinning did not help, a deeper queue or the event loop removed it.
  - Correctness: 56 asm5 stream-overflow pairs per campaign are excluded from the oracle check; bin and sep outputs are
    line-identical on them (§3a item 13). "sep" is not plain r3; the packed r39 code was never built on hardware.

## 4. Max parallelism (E2) — merging matters, radix-3 does not ([plot](plots/e2_throughput_vs_nb.png))

Post-route LUT summed over 4 CUs, against the U50's 872k LUTs:

| N_B | perpe LUT / LUTRAM | bin | r3 |
|---|---|---|---|
| 4 | 217k / 46k | 153k / 3.9k | 153k / 4.0k |
| 8 | 417k / 89k | 290k / 5.1k | 290k / 5.2k |
| 10 | 513k (59 %) / 110k | 355k (41 %) | 355k |

- perpe's per-PE banks become LUTRAM, and its clock falls fastest: 180 → 161 → 140 MHz. bin/r3 hold 180–185 MHz.
- The HBM system clock is also auto-scaled under congestion: 450 → 437–448 MHz at NB4, 378–400 at NB8 and 359 for
  perpe NB10 (`clock_scaled_to_mhz` in summary.csv).
- **NB16, DP-HLS's published config (PE64, 64 blocks):**
  - bin routes at 137 MHz: **1.61M aln/s**, 105.5 GCUPS, 19.1 W.
  - bin uses 554k LUT, 64 %.
  - perpe fails placement (LUTRAM packing), at ~820k LUT extrapolated, ≈94 %.
  - r3 fails routing (13 node overlaps) at about bin's LUT count. This is a single-seed P&R outcome at the density
    edge, not a design limit.
- **Launch ceiling.** Every NB4 point is bound by ~118k kernel calls/s card-wide (472–479k aln/s for all three
  designs). NB8 reaches 920–940k (perpe/bin/r3); bin and r3 are identical. Throughput scales with blocks per call
  rather than with clock. T_call = a + c/f fits give a ≈ 4–6 µs; PROGRESS.md has
  the details.
- **Comparison with DP-HLS (Cao et al., HPCA 2026).** The paper's 3.51M aln/s at (64,16,4) is cosim-derived (clock / cycles × blocks) and
  excludes this overhead.
- **NB10 anomaly, confirmed with the fixed host.** All three NB10 builds give 132–136k aln/s, against 940k at NB8,
  with 0 mismatches. Cause: DP-HLS's `char_t[L][N_B]` I/O arrays. With N_B=10 the m_axi ports widen only ×2
  (HLS interface report) instead of to 512 b; N_B=3 gets no widening or bursts at all and is ~5× slow (§3). Not a
  traceback effect. Non-power-of-2 N_B is excluded from the comparisons.

## 5. Off-chip TB writes (E7) — launch-bound ([plot](plots/e6_e7_write_demand.png))

The test is PE64, NB4, one CU, with each block's packed words burst-written to HBM.

| TB channels | bin aln/s | bin write GB/s | r3 aln/s | r3 write GB/s |
|---|---|---|---|---|
| 1 | 181.5k | 3.71 | 181.8k | 3.03 |
| 2 | 186.5k | 3.81 | 192.6k | 3.20 |
| 4 | 186.1k | 3.80 | 192.6k | 3.20 |

- **Correctness:** the rebuilt r3 writer, with the tail-beat fix, is bit-exact (0 mismatches on 100k, 10k mixed
  and edge).
- **Bytes:** r3 writes 18.5 % fewer.
- **Throughput:** every point sits at ≈22 µs per call, the fixed per-call cost plus ~1.3k DP cycles. The +3 % r3
  edge at ch2/4 is not rep noise: independent passes on the same bitstreams agree within about 1 % (r3 ch2 tput
  192,553, pwr-run 192,393, mix 193,233). The r3 E7 builds closed 4–6 % faster (219/225/228 MHz vs bin's
  213/216/215), which with the per-call floor accounts for the gap; it is not attributed to the write path. The E7
  tput JSONs keep only the median, not per-rep times.
- **What would show the write-path effect:** a kernel that loops over many pairs per call. Sustained write demand is
  13.8 GB/s for bin vs 11.2 GB/s for r3 at 4 blocks × 215 MHz, about one pseudo-channel.
- **Not reported:** the planned stall formula, 1 − cycles(on-chip)/cycles(E7), is invalid because the E7 kernel has
  no on-chip traceback phase.
- **Archive:** the old r3 runs with the writer bug are in `results/e7_r3_tailbug/`.

## 6. Encoder/decoder cost and GCUPS

**LUT.** HLS estimates, r3 minus bin:
- Encoder (wavefront loop): +1.9k at PE36 to +6.7k at PE128, about 235–260 LUT per 5-PE group.
- Decoder (traceback loop): +4.1k per traceback unit.

Post-route the difference nearly vanishes. r3 − bin CU LUT is −170 to +675 at N_B=1 (≤5.6 %; the decoder and
encoder constant selects pack far better than HLS predicts) and +0.4 % / −0.3 % at NB4 / NB8. HLS estimates are in
`builds/*/hls/*Iterating_Wavefronts_csynth.rpt` and `*TracebackLoop_csynth.rpt`; post-route figures are `cu_lut` in
summary.csv.

**GCUPS** (kernel / e2e, 256×256 cells):

| Config | perpe | bin | r3 |
|---|---|---|---|
| NB8 NK4 | 60.3 / 54.9 | 61.6 / 55.5 | 61.6 / 56.0 |
| NB1 PE36 | 2.73 / 2.72 | 2.72 / 2.71 | 2.44 / 2.43 |

At NB8 bin and r3 now tie exactly (940k aln/s each at 181 MHz). The 5 % gap in the interim report was run-to-run
variation from the inflight-4 measurement bug (§8).

## 7. Power

At N_B=1 every design reads 14.6–14.9 W against ~14.5 W idle, so the kernel's share is below sensor resolution.
At NB4/NB8 bin and r3 are identical (16.4–16.5 / 17.4–17.6 W). perpe draws +1.0 W at NB4 and +1.8 W at NB8 despite
its lower clock, and gets 7 % / 15 % fewer aln/J. At L2048, r3's 16 blocks draw 0.9 W more than bin's 12 and give
+20 % aln/J (old host); above the pre-run baseline that is only +2.4 %. Plot: [power](plots/power.png) (dated
2026-10-13; it has no post-cut or event-loop points).

**At chip-max (event loop, clean 20 s loaded-idle window):** board baseline follows topology, not scheme. N_B=4 r3
layouts (4–5 CUs) idle at 16.6–17.4 W, bin's N_B=2 layouts (7 CUs) at 19.6–19.9 W, stock perpe (2 CUs) at 14.8 W.
Above that baseline, energy per alignment is nearly the same for r3 and bin (12,733–13,544 aln/J; r3/bin +1.6 % at the
headline, −5.9 % at TB II=1, +4.5 % pre-cut), so the +22 … +31 % total-aln/J gains are idle power (§3a item 9). Stock
gets 4,642 aln/J above baseline, 2.9× less. The affine and two-piece runs have no clean idle window except stock, so
only their total aln/J is given.

## 8. Fairness checks

- One source tree. Only `tb_mem.h` and the TB write in `align.cpp` differ between (a), (b) and (c).
- Same scripts, inputs, node (node08) and HLS target (250 MHz, no `--kernel_frequency`).
- Each design runs at its own timing-closed clock, and the iso-Fmax result is reported by re-stamping the faster
  design's DATA_CLK down. The card reports the new clock.
- Host: §0–§3d chip pairs use the single-thread event-loop hosts (§0a), 64 reused runs per CU. Older runs (§1, §4–§7,
  E5, SW) use one issuing thread per CU, 64 runs outstanding per CU (§9). Single-CU runs are unaffected by queue depth:
  NB1 L256 gives 42.4k at 64 vs 42.3k at 4, and E7 ch2 gives 183k at 32 vs 186k at 4 (`results/diag/`).
- Correctness (qualifiers in §3a item 13): every reported run is 0 mismatches against `tools/nw_ref.py` on 10k mixed, the edge set, 100k and 20k
  pairs. L≥1024 uses LONG_TILE (integer 16-bit scores, int indices) in all three designs, and 20k-pair throughput sets.

- **Host dispatch jitter grows with CU count (measured with `HOST_CU_TIMES`, results/diag/).** Per-rep, per-CU
  completion times for 20,000 pairs:
  - bin 12 blocks (3 CUs): CUs finish within ~1–5 % of each other; best rep 0.613 s = 32.6k aln/s, median 31.9k.
  - r3 16 blocks (4 CUs): best rep 0.478 s = 41.8k, median 38.7k.
  - r3 20 blocks (5 CUs): best rep 0.540 s with all CUs equal = **37.0k**, which is what its 95 MHz predicts
    (20 × 95 MHz / 52.5k cycles = 36.2k); other reps have single CUs finishing up to 35 % late; median 27.4–29.8k.
  - So the 20-block "delivery loss" (η = 0.81) is host-side, not the fabric, and the old-host median penalises
    designs with more CUs. Best-rep r3/bin at iso-memory is +28 %, the same as the median's +30 %.
  - **Superseded (2026-10-15):** the event-loop hosts remove this jitter (CUs finish within 1–2 ms, medians within
    0.1–0.3 % of the fastest-CU capacity), so medians and sustained figures are now the fair numbers and best reps are
    no longer quoted (§0a).

## 9. Negative results, surprises and what may be new

**Measurement bug found and fixed (2026-10-12).**
- **Symptom:** with 4 runs outstanding per CU, multi-CU builds with long calls lost up to 3×. Random CUs sat idle
  between runs, a different one each rep.
- **Cause:** host/driver dispatch latency, not the device.
  - One CU runs at the ideal rate, and two scale linearly.
  - The card was at 17.5 W and 43 °C, so not throttling.
- **Fix:** 64 runs outstanding per CU puts every CU within 1 % of ideal.
- **Rerun:** every NK>1 throughput and power run. The old files are in `results/inflight4/`; the diagnostics are
  in `results/diag/`.
- **Effect:**
  - L2048: 14.5k → 41.2k (r3), 18.2k → 31.7k (bin).
  - L1024: +47–55 %.
  - NB16: +17 %.
  - NB8: +3–10 %.
  - NB4: unchanged, because it is launch-bound.

**Other negatives:**
- Radix-3 decode on the II=1 traceback recurrence is the one place it costs timing. A ROM decoder gave II=2.
- Vivado AUTO places r3's 103–104-b words in BRAM and bin's 120–130-b words in URAM. That is a pool swap, not an
  area saving.
- r3 and perpe NB16 did not route on one seed; bin did.
- perpe at L2048 used 512 RAMB36 per block, against the model's 320.
  - Each 2-bit × 34,800-deep per-PE bank is built from 32K×1 RAMB36 tiles: 2 bit-lanes × 2 depth tiles = 4 per PE.
  - The model's optimum is 5 RAMB18 at 8K×2 (2.5 RAMB36-eq).
  - This is the same tiling-choice gap as r3's 96–104-b words at L256 (§2), not a depth-cap bug in the model.
- E7 r3 tail-beat bug (§5).

**What is known vs not seen documented.** This is not a literature search. "Not seen" means it is not in the
DP-HLS paper or repo, nor in the GACT/Darwin or TALCO material we used.

| Finding | Status |
|---|---|
| 5 trits/byte (3⁵=243≤256) packing of NW 3-way pointers | Base-3 packing is textbook; we have not seen it used for FPGA TB stores |
| Radix-3 crossing a URAM width boundary gives +33 % blocks at iso-memory on long tiles | Not seen documented |
| ⌈W/72⌉ write-port rule: r3 keeps II=1 on one 72-b port where bin needs II=2 (PE45) | Follows from port width; not seen stated for TB stores |
| Decode-first + speculative next address recovers part of r3's Fmax loss | Standard retiming; applied here |
| U50 per-call floor (~118k calls/s card-wide, a ≈ 4–6 µs) vs DP-HLS's cosim-derived 3.51M aln/s | DP-HLS reports cosim cycles; the floor is not discussed there |
| DP-HLS non-power-of-2 N_B I/O collapse (NB10 ~7×, NB3 ~5×): m_axi widening/bursts fail on `char_t[L][N_B]` | Not seen documented; mechanism from HLS interface report |
| XRT queue depth: 4 outstanding runs per CU starve ≥3 CUs with ~0.4 ms calls; 64 fixes it | Queue depth is general XRT advice; the size of the effect is not seen documented |
| Several host threads blocking in `xrt::run::wait()` lose 1–10 % to issue jitter, more with more CUs, which biased multi-CU comparisons; a single-thread non-blocking event loop delivers capacity | Known engineering; the measured bias on these comparisons is ours (§0a) |
| Liveness pruning of a filled tile's pointers with an overlapped bit-exact CPU fallback (affine, +4 % over r3 on random pairs) | Novel combination (NOVELTY.md §1 #2): closest prior art is dead back-pointer deletion in on-line Viterbi, TALCO's host fallback and Scrooge's fixed-window discard |
| Vivado AUTO primitive swap between bin and r3 widths | Tool behaviour; not seen documented for this case |

## 10. Not done / next

0. (2026-10-19, open) **la_r3 NB2×NK4 (local affine, cuts) mismatches on hardware** (3,940 / 10,000 on mix; 290k cycles
   per call) although csim at NB2 passed: the NB>1 path of `dphls_local_affine_fast` is unverified on hardware. The
   only hardware mismatch in the project; excluded from every table. Not debugged.
0b. (2026-10-19, open) **Stock DP-HLS local affine never writes its stop pointer** (TB_PH is dead code), so its
   traceback runs to row/column 0 instead of stopping at the local start; report upstream. Fixed on the host by a
   best-suffix trim, verified on 34,000 hardware outputs per build against an independent SWG score (2026-10-20).
0c. (2026-10-19, not built) reloc + cuts; trim on affine/two-piece; two-piece bin + cuts + II2; semi-global affine bin.

1. (done 2026-10-13) Symmetric topology for r3: NB2×NK8 38.2k, NB2×NK9 35.8k, §3a item 4; r3 TB II=2 39.7k (§3). (done) bin 15 blocks via I/O padding: 32.5k at 120 MHz, below 14 blocks (§3). Plot: [e4_tput_vs_uram](plots/e4_tput_vs_uram.png) (stale: dated 2026-10-13, no strategy, `fall` or `fall_ii2` points, so the headline has no figure yet).
2. (done 2026-10-13) E5 on bin's 64-block L256 build: 17.3k reads/s, bit-exact (§3a).
2a. (done 2026-10-14/15) Fixed-cycle cuts on hardware, nine builds, then the event-loop re-measure: headline r3
   67,915 vs bin 55,847 aln/s (+21.6 %; 284.9 vs 234.3 GCUPS, 3,029 vs 2,316 aln/J, 12.71 vs 9.72 GCUPS/W), §0, §3c. Still open: bin TB_II=2 at NB4×NK3 and at the 15-block pad4 shape
   (§3a item 10); an E5 run of the post-cut builds.
2b. (done 2026-10-17) L256 fast-cut builds at 64 blocks: bin 86 MHz 1.47M, r3 51 MHz 1.03M aln/s; both below bin
   64 without cuts (1.68M). notes/fast/HW_RESULTS.md §8.
2b′. (done 2026-11-02) L256 multi-batch calls (FAST_KB, K=64): 48 blocks bin 3.16M / r3 3.16M aln/s, 207.3 GCUPS,
   132k / 130k aln/J; 64 blocks fail routing; double buffering 1.65× per block but loses at scale (2.64M at 32).
   notes/plan_runs/P1.md, EXECUTION_PLAN.md. Still open: E5 (10-kb reads) on the new design.
2c. (done 2026-10-16) Stock DP-HLS at chip level as the public baseline: global linear 2 blocks 4,476 aln/s, affine
   1 block 1,598 (§0b).
3. An E7 variant with many pairs per call, to get past the launch ceiling.
4. (done) E6 PE36/PE64 on hardware, §2.
5. **Follow-up: affine packing** (IDEAS.md #4). Separable layout (r3 trits for the H source + 2 raw E/F bits, 3.6 b)
   done in csim: bit-exact vs unmodified DP-HLS global_affine (34,015 short pairs; 760 at L2048 LONG_TILE vs own
   perpe build), perpe/bin/r3 all 0 mismatches. HLS NB1 (notes/affine/RESULTS.md): URAM per block bin/r3 = 8/7 at
   PE128 L256, 72/63 at PE128 L2048, equal at PE64; PE20 (2→1) is rounding-favoured. The r3 decoder is on the TB
   critical path in every pair (est. +0.5–0.8 ns, 6–12 %); +15–24 % LUT. Expected net at PE128 L2048: +0–14 %
   (7→8 blocks in 544 URAM, at 93 % fill where linear r3 lost clock), vs linear's +30 %.
   **NB1 on hardware (2026-10-13, notes/hw_followups/SW_AFFINE.md), PE128 L2048, penalties 2/−3/−2/−1:** post-route
   URAM per block bin 72 / r3 63 (model exact); bin 141 MHz, 2,616 aln/s; r3 131 MHz, 2,430 aln/s (−7 % clock and
   throughput); LUT +3 % (HLS said +22 %). 0 mismatches vs `affine_ref.py` on 31,000 pairs each. At 504 URAM (7 bin
   vs 8 r3 blocks) that bounded the gain at about +6 %, assuming bin kept its NB1 clock.
   **Chip level (done 2026-10-15, §3d):** the 7-vs-8 pair was built; bin also lost clock (141 → 114 MHz), so r3 8 vs
   bin 7 is **+14.2 %** (event-loop host), and r3 + LP 9 is +18.7 %. Not built: bin + LP.
6. **Follow-up: keeping Fmax** (IDEAS.md #6). Options: a shared traceback engine interleaving K staggered
   blocks, so the decoder gets K cycles; speculative read-ahead of the candidate next words.
7. **Follow-up: r3 for Smith-Waterman** (IDEAS.md #7). Origin tracking done in csim: bit-exact vs unmodified
   DP-HLS local_linear (49,900 pairs, PE 4–128, up to 8 chunk passes). Origin is stored as the anti-diagonal i+j
   (12 b at L2048), which is unique on a traceback path. HLS cost per block at PE128 L2048: LUT est 54.6k (bin+END)
   → 75.7k (r3+origin), TB loop 5.9 → 6.0 ns, II=1. Running-score stop is a convention change ("0 wins ties"),
   differs from stock on 6.6–21 % of paths.
   **On hardware (2026-10-13, notes/hw_followups/SW_AFFINE.md), PE128 L2048, 0 mismatches vs `sw_ref.py`:**
   - r3 + origin NB1: 150 MHz, 27 URAM, 2,802 aln/s (full pairs), the same as global-linear r3 NB1 (149 MHz,
     2,815), at twice its LUT per block (41.7k).
   - bin + END 12 blocks (NB4×NK3): 144 MHz, 32.1k aln/s on mix pairs (30.8k full), 19.3 W, ~1,650 aln/J.
   - **r3 + origin 16 blocks (NB4×NK4): failed routing** (global congestion level 7; 605k LUT placed, 85 % of the
     device, 99 % of CLBs). Origin tracking adds +17 % LUT per block over bin+END (37.8k vs 32.4k routed). A
     16-block bin+END build would also need ~518k LUT, so the limit is 16 blocks of a kernel twice global-linear's
     size, not r3 alone. **SW at PE128 L2048 is LUT-bound before it is URAM-bound, so r3's memory saving does not
     turn into blocks there.** Untested so far: 14 blocks (NB2×NK7), or cutting LUT per block first.
   - **Chip-scale SW done (2026-10-17, notes/local/CHIP_RESULTS.md):** cuts ported (`dphls_local_fast/`, csim
     bit-exact). bin + END 12 + cuts 39,282 aln/s vs r3 + origin 10 + cuts 31,689 (0.81×); 8 builds failed routing
     (r3 12 in every variant, r3 14, bin 14). TB_II=2 does not help SW (wavefront loop is critical).

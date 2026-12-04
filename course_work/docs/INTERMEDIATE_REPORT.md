# Intermediate Report: Radix-3 Traceback Packing for FPGA Sequence Alignment

Status: 1 November 2026; results updated 22 November 2026. Platform: AMD Alveo U50. All throughput numbers are measured on the board and are
bit-exact against an independent software oracle unless marked *estimate*.

Interactive summary page (diagrams, block calculator): https://claude.ai/artifact/PybpRnqu8m4Xq6oua9NeSF (copy in
`notes/artifact/radix3-story.html`).

Detailed sources: `REPORT.md` (full lab notebook), `NOVELTY.md` (novelty verdicts and best-design tables),
`EXECUTION_PLAN.md` (current plan and status log), `notes/` (per-study write-ups), `results/` (one JSON per run).

---

## 1. Summary

- **Problem.** Sequence alignment with traceback (Needleman-Wunsch, Smith-Waterman, Gotoh affine and their
  variants) is limited by **memory, not arithmetic**. Each matrix cell needs only a few adds and compares, but
  every cell also leaves a traceback pointer that must be stored until the alignment is traced back. On an FPGA,
  that pointer storage decides how many aligners fit on the chip. On GPUs and CPUs, it decides memory traffic.
- **Idea (r3).** A linear-gap pointer has 3 possible values (diagonal, up, left), so it carries log₂3 ≈ 1.585 bits
  of information, but every published accelerator stores 2 bits. We pack 5 pointers into one byte (3⁵ = 243 ≤ 256),
  which is **1.6 bits per cell**, 20 % less than 2 bits and within 1 % of the theoretical floor. Decoding sits
  inside the traceback loop.
- **Why it matters on this chip.** U50 on-chip memory (URAM) comes in 72-bit-wide columns. A 128-PE wavefront of
  pointers is 256 bits in binary (4 columns) but 208 bits in r3 (3 columns). This one-column difference is 25 %
  less URAM per aligner block, which becomes **20 blocks instead of 16** on the full chip at 2,048 bp tiles.
- **Current bests (22 November 2026).** Each cell is the best exact result on the card, whatever design reaches
  it. GCUPS = kernel aln/s × L² / 10⁹ (full matrix). Full traceback to the host, run-time scoring, one U50.

  | | Long reads (2,048 bp tiles) | Short reads (256 bp) |
  |---|---|---|
  | **NW (global linear)** | **1,526.3 GCUPS**: 363,895 aln/s, r3, 20 blocks of 256 PEs × 2 cells, 203.9 MHz | **1,998.6 GCUPS**: 30.50M aln/s, bin, 32 engines (NB8 × NK4), 253.3 MHz, free-running fill + walker, host `--kb-balance` (effective 3,125 pairs per call) |
  | **SWG (local affine)** | **320.3 GCUPS**: 76,374 aln/s at 2/−3/−2/−2, bin, 12 blocks of 128 PEs + chasing store, 234.4 MHz (default 2/−3/−2/−1: 317.8 GCUPS, 75,766) | **523.0 GCUPS**: 7.98M aln/s, 8 engines, 264 MHz, free-running fill + walker + C-slow cell (2 interleaved pair streams per engine) |

  Side rows (2,048 bp): semi-global linear 999.8 GCUPS; global affine 508.7 GCUPS; NW with fixed scoring 1,518 GCUPS
  (separate row, one bitstream per scoring).
- **Headline (global linear, 2,048 × 2,048 tiles, full matrix, full traceback, measured).**
  - Stock DP-HLS (the public HLS framework we start from), built and measured by us on the same board:
    **4,476 aln/s, 18.8 GCUPS**.
  - Best design without r3 (our other optimizations): **101,929 aln/s, 427.5 GCUPS** (bin, 12 blocks, 2 cells per
    PE; bin lacks the later traceback and chasing work).
  - Best design with r3: **363,895 aln/s, 1,526.3 GCUPS** (203.9 MHz, **20 blocks of 256 PEs × 2 cells**,
    **81.3× stock**), 11,064 aln/J at 32.9 W: difference PE, a one-port streaming traceback with a compact decider,
    many batches per kernel call, and a chasing store that overlaps each traceback with the next fill in the same
    memory. 20 blocks fit only with r3 (in the earlier 4-cell design bin needed 30 URAM per block, so 16 blocks). The previous best was 304,164 aln/s
    (1,275.8 GCUPS) with 128 PEs × 4 cells at 156 MHz.
  - Like for like, the r3 vs bin ratio is about +22 % at 2 cells per PE, where memory sets the block count.
  - Fair-comparison caveat: with one cell per PE, bin's lighter blocks clock much higher once every clock fix is
    applied, and r3 leads by only +3 to +12 %.
- **Where r3 helps.** r3 is one optimisation among several. It helps where the traceback store's URAM caps the block
  count, which today means the long-read NW designs: NW long reaches 20 blocks only with r3, and semi-global gets 16
  blocks vs 12. Earlier, at matched designs, it also gained +10 to +28 % in global affine, local affine and two-piece
  affine.
- **Where r3 does not help.**
  - SWG long now: a split store (URAM plus a BRAM sidecar) fits 12 blocks without r3, and the chased r3 build closed
    at 207 MHz vs 234.4 MHz for binary, so binary packing is the SWG best.
  - Short tiles (256 bp), where memory does not bind. r3 was not built for the new short-read engines.
  - Plain Smith-Waterman (local linear), where the extra decode logic makes the design logic-bound.
- **Short reads.** New short-read engines keep the query resident and stream pairs back to back. NW short went from
  3.16M aln/s (207 GCUPS, 1 November) to 29.33M (1,922.5 GCUPS, 40 engines, 195.9 MHz) and now 30.50M (1,998.6
  GCUPS, 32 engines, 253.3 MHz). SWG short went from 5.71M (374.0 GCUPS, 185.9 MHz) to 7.98M (523.0 GCUPS, 264 MHz).
  See Section 7.3.
- **Tile size and metrics.** For real long reads, reads per second at an acceptable accuracy is what users care
  about, not GCUPS. Smaller tiles align reads faster but lose accuracy when reads contain large indels. r3 helps
  exactly in the large-tile regime, which is the one needed when large indels or structural variants matter
  (Section 9).

---

## 2. Background and motivation

### 2.1 Sequence alignment in one paragraph

Aligning a read against a reference means filling a dynamic-programming (DP) matrix. A 2,048-letter query
against a 2,048-letter reference is a 2,048 × 2,048 matrix of about 4.2 million cells. Each cell takes the best of
three moves (diagonal = match/mismatch, up = gap in one sequence, left = gap in the other) and records which move
won: the **traceback pointer**. After the matrix is full, the alignment is recovered by following pointers back
from the end cell. **GCUPS** (giga cell updates per second) counts filled cells per second.

### 2.2 Popular alignment algorithms are memory- and bandwidth-limited, not compute-limited

- **The arithmetic is trivial.** A cell is a few small-integer adds and a 3-way max: no multipliers. Our designs
  use about one DSP per aligner block, i.e. none of the chip's 5,952 DSPs matter.
- **The pointers are large.** At 2 bits per cell, one 2,048² tile is about 1 MB of pointers. The scores themselves
  are not stored for the whole matrix (one boundary row, about 0.1 Mbit, is enough), so pointer storage dwarfs
  everything else.
- **On FPGAs this sets parallelism.** Stock DP-HLS stores pointers in per-PE BRAM banks and runs out of BRAM at
  **2 blocks** (global linear) or **1 block** (affine) at 2,048 bp tiles, even though logic for many more is
  available. After we fix the storage layout, the full chip is URAM-bound at 2,048 bp.
- **In the literature the same limit shows up everywhere** (from our literature review, `REPORT.md` §3b and
  `COMPARISION_AND_FIXES_REPORT.md`; not all papers re-checked):
  - GACT-X inside minimap2 on AWS F1 peaks at 4 kb tiles and gets worse beyond, attributed to BRAM saturation by
    direction pointers.
  - Darwin-WGA shows traceback memory is the knob that limits tile size, throughput and alignment quality.
  - On GPUs, AGAThA's speedup drops sharply once it writes a full direction matrix. G3SA recovers part of that with
    checkpointed ("gridded") traceback.
  - WFA-FPGA and other designs push backtrace to the host CPU and become limited by host-link bandwidth.
  - Our own off-chip experiment (E7) writes pointers to HBM; there r3 cuts the bytes written by 18.5 %.

So shrinking pointer storage is a direct lever on throughput, which is what r3 does.

### 2.3 Platform and starting point

- **Board:** AMD Alveo U50: 872k LUTs, 5,952 DSPs, 1,344 RAMB36 (1,163 usable), 640 URAM (544 reachable by
  kernels; one URAM = 72 bits × 4,096 deep = 288 Kb), 32 HBM channels.
- **Framework:** DP-HLS (Cao et al., HPCA 2026), an open-source HLS framework with 15 alignment kernels. We use
  its kernels as the baseline and the oracle definition, and modify its traceback storage and control.
- **Vocabulary:**
  - **PE** (processing element): computes one cell per cycle. A **block** is one 128-PE systolic array plus its
    own traceback store and traceback engine. Nothing is shared between blocks.
  - **Strip:** a block walks the 2,048-row matrix in 16 strips of 128 rows; each strip takes 2,048 + 127 = 2,175
    cycles, so the store is 34,800 words deep (9 URAM rows).
  - **CU** (compute unit): one kernel instance with its own 3 HBM channels; a CU holds NB blocks and finishes a call
    when its slowest block finishes. Total blocks = NB × NK (CUs); NB must be a power of two and NK ≤ 10.
  - **Tile:** the square submatrix one block aligns in one go (2,048 × 2,048 or 256 × 256 here).

---

## 3. The story so far

1. **Port and measure stock DP-HLS on the U50.** It builds, but per-PE BRAM banks limit it to 2 blocks (linear)
   or 1 block (affine) at 2,048 bp: 4,476 and 1,598 aln/s.
2. **Merge pointers into wide words (bin).** One wavefront's 128 pointers become one 256-bit word in URAM. This is
   known practice elsewhere, but new for DP-HLS: 2 → 14 blocks, about 12× stock. This is the strongest non-r3
   baseline we could build and we treat it as the real competitor.
3. **Radix-3 packing (r3).** 208-bit words in 3 URAM columns instead of 4: 20 blocks at chip scale, against bin's
   14 (16 after the later trim optimization).
4. **Fix the measurement.** The original host program let CUs starve (4 runs in flight; one thread per CU). A
   single-thread event loop with 64 runs in flight made every CU run at its ideal rate and changed several
   comparisons by up to 3×. All numbers in this report use the corrected host.
5. **Cut fixed cycles in the kernel** (−23 % cycles) and **relax the traceback loop** (TB_II=2: one step every two
   cycles; it raised r3's 20-block clock from 95 to 125 MHz before the cuts, 146 MHz after).
6. **Extend r3 to other algorithms:** semi-global, global affine (with a new exact flag-relocation trick), local
   affine, two-piece affine, Smith-Waterman, banded two-piece.
7. **Long reads:** a GACT-style host tile driver aligns 10 kb reads as chains of tiles; tile size studied for
   accuracy and speed.
8. **Audits and bias passes** (twice), novelty review against the literature, and an advisor review of the
   comparison report.
9. **This week:** an execution plan to find remaining speed (Section 7).

---

## 4. The r3 idea in detail

### 4.1 Packing

- Linear-gap pointer ∈ {diag, up, left}. Five pointers p₀…p₄ become one byte b = Σ pᵢ·3ⁱ (≤ 242).
- A 128-PE wavefront = 26 bytes = 208 bits → 3 URAM columns (216 bits). Binary needs 256 bits → 4 columns (288).
- The traceback reads one word per step and extracts the needed trit with a small divide-by-3 lookup. That decode
  is the only added logic, and it sits on the traceback loop's critical path.

### 4.2 Why the column boundary matters

URAM is allocated in whole 72-bit columns. A 20 % bit saving is worth nothing if both encodings round up to the
same column count. At PE128 it is 4 → 3 columns (−25 % URAM per block); at PE64 both need the same space (no gain).
**The gain is a quantisation effect: the design is chosen so the packed word drops below a column boundary.**

A related port effect: a URAM write port is 72 bits wide, so a word needs ⌈W/72⌉ port writes. At small PE counts
(PE45) r3's word fits one port and keeps II=1 where bin needs II=2.

### 4.3 Blocks that fit (2,048 bp, PE128)

| Scheme | URAM per block | Max by memory (544 URAM) | Blocks built (NB × NK) |
|---|---|---|---|
| Stock (per-PE BRAM banks) | 1,052 RAMB36 for 2 blocks | 2 | 2 |
| bin | 36 | 15 | 14 (2 × 7) |
| bin + trim (drop the half-empty 9th URAM row) | 32 | 17 | 16 (4 × 4) |
| **r3** | **27** | **20** | **20 (4 × 5)** |

### 4.4 Extending r3 beyond linear gaps

- **Affine (Gotoh)** has three score layers, so a pointer is a trit plus an insertion flag plus a deletion flag
  (12 states, 4 bits in binary).
  - "Separable" r3 packing gives 3.6 bits per cell.
  - **Flag relocation** (ours): when the left neighbour's best score came from the insertion layer, this cell's
    insertion flag is "extend", and similarly for deletions. This leaves 6 codes, 2.625 bits per cell. It is
    **exact when mismatch > 2·gap-open and gap-extend ≤ 0**; we proved this, and the host refuses other scorings.
- **Two-piece affine** (minimap2-style): we showed only 39 of 80 encoded pointer states are reachable and use a
  separable layout: 90 instead of 117 URAM per block.
- **Smith-Waterman (local linear)** has a 4th "stop" state. We drop it by tracking the alignment origin, which
  makes r3 apply but costs +21 % logic per block.
- **Liveness pruning** (keep only pointers a traceback can reach, CPU fallback on overflow) worked but is
  superseded at 2,048 bp by flag relocation.

---

## 5. Other optimizations (with and without r3)

| Optimization | What it does | Measured effect | Novelty (NOVELTY.md) |
|---|---|---|---|
| **bin** (merged pointer words) | One wide URAM word per wavefront instead of per-PE banks | 2 → 14 blocks, about 12× stock | Known elsewhere; new for DP-HLS |
| **Fixed-cycle cuts** (FAST_INIT/CHUNK/IO/TBOUT/INST) | Remove init loops, per-strip setup loops, wide I/O, write only the used part of the traceback output, one module per block | −23 % cycles per alignment | Known engineering |
| **TB_II=2** | Traceback takes one step every 2 cycles | r3 20 blocks: 95 → 125 MHz pre-cut; bin 136 → 172 MHz | Known technique |
| **Trim** | Drop the half-empty 9th URAM row | bin 36 → 32 URAM, 14 → 16 blocks; r3 unchanged | Ours |
| **FAST_TBOUT=3 (this week)** | Traceback path packed inside the traceback loop; no shared 64-bank output buffer | Removes the longest wires: r3 146 → 152 MHz, bin 157 → 169 MHz | Written and HLS-probed on 2026-10-14 but rejected then (it slowed the II=1 traceback loop); adopted this week under TB_II ≥ 2 after the timing analysis |
| **FAST_COLSEL (index-free wavefront loop)** | Per-wavefront conditions registered one iteration ahead; one-hot column injection; shifting reference word | All 20 worst paths had started at the loop index: r3 176 → 213 MHz, −60k LUT; bin to 258 MHz with TB_II=3 | Ours (found by the research scout in the timing report) |
| **FAST_DIFF (difference-recurrence PE)** | PEs pass 3-bit score differences instead of 16-bit scores; adder-free compares; exact (51 csim runs, card) | −61 % LUT (325k → 127k), 226 MHz, 97,830 aln/s at 20 blocks | Known math (Suzuki & Kasahara 2018); new in a traceback FPGA systolic array as far as we found |
| **FAST_WF2 (two cells per PE per cycle)** | Two wavefronts per iteration, double-width store words | Halves the fill (46k → 28k cycles/alignment); with FAST_DIFF 16 blocks at 220 MHz: **124,361 aln/s** | Known idea; enabled by the small difference PE |
| **TB_II=3 (this week)** | Three cycles per traceback step, URAM output registered | r3 152 → 176 MHz for +6 % cycles: 76,615 aln/s | Known technique |
| **Event-loop host** | One thread, non-blocking polling, 64 runs in flight | Recovers 4–9 %, up to 3× in early multi-CU runs | Known engineering |
| **SG_MAX1** | Semi-global keeps one max tracker instead of 128 | −34 % LUT (HLS) | Ours (simple) |
| **Host trim for local affine** | Turns stock's untrimmed path into true Smith-Waterman-Gotoh | 0 score mismatches on 34,000 outputs per build | Ours (bug workaround) |
| **Multi-batch calls (FAST_KB, this week)** | Kernel loops over K batches per call | 256 bp: 1.68M → 2.27M (32 blocks) → **3.16M** (48 blocks) | Known technique; large measured effect |
| **Double buffering (FAST_DBUF, this week)** | Fill of batch k+1 overlaps traceback of batch k | **1.65× per block** (1.47k vs 2.44k cycles per batch) but +48 % LUT: 16 blocks 1.92M; 32 blocks only 123 MHz → 2.64M, below 48 blocks without it | Known technique |

---

## 6. Results

### 6.1 Best designs per algorithm (2,048 × 2,048 tiles, full matrix, measured, bit-exact; updated 2026-11-22)

GCUPS = aln/s × 2,048² / 10⁹. aln/J = alignments per joule of board power. Source: `REPORT.md` §0.0.

| Algorithm | Stock DP-HLS | Best without r3 | Best with r3 | r3 vs without | Best vs stock |
|---|---|---|---|---|---|
| Global linear (Needleman-Wunsch) | 4,476 (18.8 GCUPS) | 101,929: bin 12 blocks, difference PE + 2 cells, 249 MHz (427.5 GCUPS, 5,148 aln/J) | **363,895**: r3 20 blocks of 256 PEs × 2 cells, chasing store, 203.9 MHz (**1,526.3 GCUPS**, 11,064 aln/J) | +257 % vs bin as built; about +22 % like for like at 2 cells | 81.3× |
| Semi-global linear | 4,303 (18.0) | 145,495: bin 12 blocks, 2 cells, 271 MHz (610.3) | **238,373**: r3 16 blocks, 4 cells + chasing store, 153.5 MHz (**999.8**, 8,273 aln/J) | +63.8 % as built; +32.3 % like for like at 2 cells | 55.4× |
| Global affine (Gotoh) | 1,598 (6.7) | 32,941: bin 10 blocks, relocation + cuts, 142 MHz (138.2) | **121,287**: r3 12 blocks of 256 PEs, split store, 230 MHz (**508.7**, 2,901 aln/J) | +268 % as built (bin is the older design) | 75.9× |
| Local affine = Smith-Waterman-Gotoh | 1,605 (6.7) | **76,374** at 2/−3/−2/−2 (**320.3 GCUPS**); 75,766 at default 2/−3/−2/−1 (317.8): bin 12 blocks of 128 PEs + chasing store, 234.4 MHz, 2,123 aln/J | 70,873 at 2/−3/−2/−2: r3 12 blocks, no chasing store, 222.4 MHz (297.3); the chased r3 build closed at 207 MHz (68,080) | bin now best (−7.2 % for r3 at 2/−3/−2/−2) | 47.2× (default scoring) |
| Two-piece affine | does not build as published | 10,725: bin 4 (45.0) | **13,710**: sep 5, 119 MHz (**57.5**) | **+15 … +28 %** | – |
| Smith-Waterman (local linear) | not built | **39,282**: bin + stop 12 (164.8) | 31,689: r3 + origin 10 (132.9) | **−19 %** (logic-bound) | – |
| Banded two-piece (band 500) | 2,370 | **14,585**: bin 7 (77 MHz) | sep 7 failed routing | no gain | – |
| Global linear, fixed scoring (separate row) | – | – | 361,930: r3 20 blocks, constant-table cell, 185.3 MHz (1,518 GCUPS) | – | – |

Notes:
- "As built" ratios compare against an older bin design that lacks later work (multi-cell PEs, chasing store,
  streaming traceback). The like-for-like ratio is the fairer measure of what r3 itself buys.
- r3 pays where the traceback store caps the block count: the long NW designs (global linear 20 blocks only with
  r3; semi-global 16 vs 12). For SWG long the split store fits 12 blocks without r3, and binary closes at a higher
  clock with the chasing store, so binary is the SWG best.
- Two-piece is given as a range because the bin arm with all optimizations was not built and the point estimate
  is seed-sensitive.
- Semi-global affine was built only as r3 (15,616 aln/s), so it has no ratio.
- Every chip point is one place-and-route run. A ±10 MHz clock swing moves ratios by about ±8 %.
- The two-piece, Smith-Waterman and banded rows date from October and have not received the later work.

### 6.2 Short tiles (256 × 256)

Global linear (NW). The last three rows are the new short-read engines (Section 7.3); the rest is the 1 November state.

| Design | Blocks | MHz | aln/s | GCUPS | Notes |
|---|---|---|---|---|---|
| Stock DP-HLS (old host) | 32 | – | 846,549 | 55.5 | |
| Previous best: bin, no cuts | 64 | 137 | 1.68M | 109.9 | Launch- and kernel-bound |
| Previous best r3 | 64 | 51 | 1.03M | 67.8 | Clock collapsed (device 99 % full) |
| bin + cuts + multi-batch (K=64) | 32 | 170 | 2.27M | 148.5 | |
| r3 + cuts + multi-batch (K=64) | 32 | 165 | 2.20M | 144.1 | |
| bin + cuts + multi-batch (K=64) | 48 | 161 | 3.16M | 207.3 | Best on 1 November |
| r3 + cuts + multi-batch (K=64) | 48 | 162 | 3.16M | 207.3 | Ties bin |
| bin + cuts + multi-batch, 64 blocks | 64 | – | – | – | Failed routing (418k overlaps) |
| bin + double buffer + multi-batch | 16 | 177 | 1.92M | 125.9 | 1.65× per block |
| bin + double buffer + multi-batch | 32 | 123 | 2.64M | 173.0 | Clock loss outweighs the gain |
| Short-read engine round 1 (dphls_short), 5,000 pairs per call | 40 engines | 195.9 | 29.33M | 1,922.5 | Query resident, pairs streamed (2026-11-15) |
| Round 4 (dphls_short4), 40 engines, floorplan fpB2 | 40 engines | 193.5 | 28.97M | 1,898.9 | Routed only with a floorplan; slower, not adopted |
| **Round 4 (dphls_short4), `--kb-balance`** | **32 engines** | **253.3** | **30.50M** | **1,998.6** | **Current best**; free-running fill + walker; 1,876.5 GCUPS at 256 pairs per call |

- At 256 bp memory does not bind, so r3 gives no advantage (r3/bin = 0.97 at 32 blocks, 1.00 at 48).
- With host transfers included (end-to-end), the 48-block design delivers 2.30M aln/s; host transfers now cost
  27 %. For the new engines end-to-end is PCIe-bound (round 1: 7.22M aln/s, 473 GCUPS).
- r3 was not built for the new engines.

SWG (local affine) at 256 bp: **7.98M aln/s = 523.0 GCUPS** (2026-11-20), 8 engines × 256 PEs, 264.0 MHz,
free-running fill + walker and a C-slow cell with 2 interleaved pair streams per engine, 1,250 pairs per call
(499.2 GCUPS at 256), 136,188 aln/J at 56.0 W, exact on 17/17 card runs at three scorings. Previous: 5.71M = 374.0
GCUPS at 185.9 MHz (2026-11-16).

### 6.3 Resources (routed, kernel only)

| Design | Blocks | MHz | LUT | RAMB36 | URAM | DSP |
|---|---|---|---|---|---|---|
| Global linear, stock | 2 | 118 | 42.4k | 1,052 | 0 | 2 |
| Global linear, bin + trim | 16 | 157 | 305.9k | 92 | 512 | 16 |
| Global linear, r3 | 20 | 146 | 384.0k | 125 | 540 | 20 |
| Global linear, r3 + TBOUT=3 + TB_II=3 (new best) | 20 | 176 | 385.1k | – | 540 | – |
| Global linear, bin + trim + TBOUT=3 (new best without r3) | 16 | 169 | 305.3k | – | 512 | – |
| Global affine, bin-reloc | 10 | 120 | 327.1k | – | 540 | – |
| Global affine, r3-reloc | 12 | 114 | 383.5k | – | 540 | – |
| Local affine, bin | 7 | 125 | 344.4k | – | 504 | – |
| Local affine, r3 | 8 | 128 | 445.5k | – | 504 | – |
| Smith-Waterman, bin + stop | 12 | 131 | 414.1k | – | 432 | – |
| Smith-Waterman, r3 + origin | 10 | 127 | 412.7k | – | 270 | – |
| 256 bp, bin + multi-batch | 48 | 161 | 473.6k | 150 | 96 | – |
| 256 bp, r3 + multi-batch | 48 | 162 | 482.3k | 438 | 0 | – |

- DSPs are irrelevant (about one per block).
- r3's extra logic per block vs bin: about 0 % in global linear, +4 % affine, +5 % two-piece, +13 % local affine,
  +20 % Smith-Waterman with origin tracking. It sits in the traceback decoder.

### 6.4 Energy

- Global linear: r3 3,029 aln/J vs bin 2,707 aln/J (+12 %) vs stock 284 aln/J.
- Much of the r3 vs bin energy difference is board baseline power (different CU counts idle differently). Above
  the loaded-idle baseline, r3 vs bin is within ±6 %.
- 256 bp, 48 blocks with multi-batch calls: bin **132,370 aln/J** (23.9 W, 8.67 GCUPS/W), r3 129,925 aln/J
  (24.3 W); the previous 256 bp best was 87,443 aln/J (+51 %).

---

## 7. This week: execution plan results (EXECUTION_PLAN.md)

| Phase | Idea | Outcome |
|---|---|---|
| P0 | Find what limits the clock (timing reports, no builds) | At 20 blocks the r3 traceback paths and the shared PE score chain are within 0.02 ns; 70–74 % of delay is routing. The chip is congestion-bound, so pipelining r3's decode alone would gain < 1 %. |
| P2 | Pipeline r3's slowest path | Skipped because of P0 |
| P4 | Overlap consecutive strips (save 15 × 127 drain cycles, about 4 %) | Deferred: changes traceback addressing and r3 byte-lane writes; no block-count change |
| P3 | 256-PE blocks at 2,048 bp (halve the strips) | **Failed routing** (52,922 node overlaps; pre-cut attempt had 19). Refuted on U50 |
| P1 | Many batches per kernel call (FAST_KB) | **Works.** 256 bp: 2.27M (32 blocks), then **3.16M** at 48 blocks. Bit-exact |
| P6 | Double buffer (fill next batch while tracing the previous one) | HLS dataflow did not overlap batches; explicit ping-pong does. **1.65× per block** (16 blocks: 1.92M, exact) but +48 % LUT: r3 32 unroutable, bin 32 first unroutable (302k overlaps), then 123 MHz → 2.64M after removing a duplicate copy module. Below the 48-block design without it. Closed |
| P7 (idea) | One traceback unit shared by 2–4 fill blocks | Not built. Useless at 2,048 bp (memory-bound, traceback becomes serial: −25 %). At 256 bp it would not rescue double buffering: bin's traceback is only ~1k LUT per block; the extra logic is the doubled buffers and muxes |
| Scaling | r3 48 and bin 64 blocks at 256 bp | r3 48: 3.16M (= bin 48). bin 64: failed routing. 48 blocks is the maximum |

**Takeaway:** the large gains at short tiles come from host-call amortisation and block scaling, not from r3.

### 7.1 Clock (Fmax) phase, 2048 bp (notes/plan_runs/F.md)

| Build | Blocks | MHz | aln/s | GCUPS | Worst paths |
|---|---|---|---|---|---|
| r3, single block, headline flags | 1 | **196** | – | – | TB loop only |
| r3 headline before | 20 | 146 | 67,915 | 284.9 | TB → output buffer (82-column wire), TB loop, PE chain |
| r3 + TBOUT=3 | 20 | 152 | 70,187 | 294.4 | TB loop (long URAM wires) |
| r3 + TBOUT=3 + TB_II=3 | 20 | 176 | 76,615 | 321.3 | PE chain + index decode (see 7.2) |
| bin + trim + TBOUT=3 | 16 | 169 | 61,742 | 259.0 | PE chain (19 of 20) |

- The single-block build showed the 20-block clock was placement and congestion, not logic: 146 vs 196 MHz.
- `TBOUT=3` packs the traceback path inside the traceback loop, which removes the shared 64-bank output buffer and
  its long wires. `TB_II=3` gives the traceback loop a third cycle so the URAM output can be registered, splitting
  the long wires to a block's scattered URAMs. It costs 2.6k cycles per call (6 %) and gains 20 % clock.
- No data path crosses the chip's die (SLR) boundary; the problem is spread within a die.
- r3 vs bin widened to +24.1 % here, but only because bin had not yet received the next fixes (see 7.2).

### 7.2 Index-free loop, difference PE, two cells per PE (2026-11-06 … 11-08)

| Global linear 2048 bp | Blocks | MHz | LUT | aln/s | GCUPS | aln/J |
|---|---|---|---|---|---|---|
| r3 + COLSEL | 20 | 213 | 325k | 90,323 | 378.8 | 3,687 |
| bin + COLSEL + TB_II=3 (+ trim) | 16 | 258 | – | 87,547 | 367.2 | 3,589 |
| r3 + DIFF (1 cell) | 20 | 226 | 127k | 97,830 | 410.3 | 4,902 |
| bin + DIFF (1 cell, no trim) | 14 | 214 | – | 63,985 | 268.4 | 3,004 |
| r3 + DIFF + WF2 (2 cells) | 16 | 220 | 168k | 124,361 | 521.6 | 6,087 |
| r3 + DIFF + WF2 + TBWIN (traceback II=1) | 16 | 278 | 274k | 183,028 | 767.7 | 7,438 |
| + KB (64 batches per kernel call) | 16 | 285 | 284k | 205,004 | 859.8 | 8,015 |
| + 4 cells per PE + index-free loop + trim (C = 4) | 16 | 191 | 520k | 229,615 | 963.1 | 8,175 |
| + shrunk traceback block, 20 blocks (r3 only) | 20 | 169 | 653k | 250,514 | 1,050.7 | 8,191 |
| + compact decider only (DEC2), 20 blocks | 20 | 171 | 634k | 258,400 | 1,083.8 | 8,696 |
| **+ chasing store (traceback overlapped with the next fill)** | **20** | **156** | 654k | **304,164** | **1,275.8** | **9,522** |
| + KB + I/O overlap (IOOV) | 16 | 273 | 304k | 201,152 | 843.7 | – |
| r3 + DIFF + WF2, 18 blocks (9 CUs) | 18 | 163 | 208k | 103,138 | 432.6 | 4,547 |
| bin + DIFF + WF2 | 12 | 249 | 117k | 101,929 | 427.5 | 5,148 |

- All bit-exact on the card (corr 10k, edge, tput 20k). r3 vs bin: +3.2 % (COLSEL), +11.7 % (best 1-cell designs),
  **+22.0 % (2 cells per PE)**, where memory binds again (bin 40 URAM per 2-cell block → 12 blocks, r3 30 → 16).
- Also tried: Vivado retiming alone (no gain), 2 cells per PE without DIFF (157 MHz single block, too much logic at
  chip scale), RapidWright (tooling works; parked — the placement loss is now ~2 %).
- Semi-global with TBOUT=3 + TB_II=3 + COLSEL: r3 85,342 aln/s (+45 % vs 2026-10-19), bin 62,288 → r3 +37.0 %.
- 1024 bp tiles (bin, TBOUT=3, no COLSEL/DIFF yet): 24 blocks 278.6 GCUPS, 32 blocks 321.7 GCUPS.
- Next: the chasing store (hide the ~30 % traceback share), DIFF + COLSEL for 1024 bp, DIFF for the other kernels.
- After both fixes, all 20 worst paths of the r3 build are the PE chain too (17 logic levels): both arms are now at
  the same limit. The remaining 176 → 196 MHz gap is congestion around the PE chain, which placement regions
  (pblocks) or RapidWright might address; traceback changes cannot.
- Still open: per-CU placement regions (pblocks); RapidWright pre-placed blocks (waiting on a decision); applying
  TBOUT=3 / TB_II=3 to the other algorithms.

### 7.3 2026-11-14 to 2026-11-22

Tags: *card* = measured on the U50, exact; *chip* = routed clock from the build report; *OOC* = one compute unit
synthesised and placed out of context; *model* = estimate. Details are in `EXECUTION_PLAN.md` from 2026-11-17 on.

**Chasing store for SWG long (card).** SWG long had never received the chasing store that the NW designs use. On
bin, 12 blocks of 128 PEs, it reached 234.4 MHz and 76,374 aln/s (320.3 GCUPS) at 2/−3/−2/−2. That is +7.8 % over
the previous best (r3, 70,873) and +12.1 % at default scoring (75,766 vs 67,613). The chased r3 build closed at only
207 MHz (68,080), so binary packing now wins for SWG. A 256-PE version with the chasing store was exact but closed at
164.4 MHz, so it was not adopted. The 256-PE fill sets the clock there, not the chase logic.

**Short-read engines (card).** The new engines keep the query resident in the block and stream reference pairs
back to back, with two windowed walkers per engine. NW short round 1 ran 40 engines at 195.9 MHz (29.33M aln/s,
1,922.5 GCUPS). Every later 40-engine build failed routing. The 32-engine round 4 build (NB8 × NK4) routed at 253.3
MHz and gives 30.50M aln/s (1,998.6 GCUPS) once calls are balanced over the 4 CUs (host `--kb-balance`). At 5,000
pairs per call the set split into 5 calls on 4 CUs. A 40-engine floorplan (fpB2) did route, at 193.5 MHz
(chip), but ran 28.97M aln/s on the card, below the 32-engine design. Not adopted. Break-even for 40 engines is about
204 MHz.

**Free-running and C-slow recipe.** The HLS stall-enable net fanned out to about 54k flip-flops and capped the
clock. Running the fill and the walker as free-running `hls::task` processes removes that net. For SWG we also split
the cell into two pipeline stages (C-slow) and feed each engine 2 interleaved pair streams, so the extra stage costs
no throughput. Either change alone gave little in OOC (C-slow alone 311 MHz, free-running alone 319 MHz); together
they reached at least 459 MHz (OOC). On the chip: SWG short 185.9 → 264 MHz, 374.0 → 523.0 GCUPS (card). NW short
used the free-running fill and walker but not the C-slow cell (40 engines would need about 1,360 RAMB36, over the
1,344 on the chip). Its clock went 195.9 → 253.3 MHz, but that also includes the move from 40 to 32 engines, so
the two numbers are not like for like.

**DEC3 for NW long (in progress).** The decider fixes from the SWG traceback were ported to the NW-long decider
(TbDecider2): a D = A − F counter, a registered ring insert, a non-blocking packet read and narrower
types. csim and multi-call cosim are exact and cycles are unchanged. One-CU OOC went 299 → 351 MHz and the CU uses
19.7 % fewer LUTs. The 20-block chip (job 132277) was still routing at the last log entry (2026-11-21), so there is
no chip clock or card result yet. Model: +8 to +12 % clock, about 1,650 to 1,710 GCUPS.

**Routing and floorplan findings.**
- NW-short round 4 failed routing because one CU's fill engines were stretched into a BRAM-less "attic" strip above
  the static DMA region, away from their RAMB36. About 60 % of the overlaps sat there. Fill-only pblocks failed in
  placement; whole-CU floorplans routed but at a lower clock.
- The placer's congestion table predicts these failures about 2.5 h into placement (4.5 to 4.7 h after submit in
  the old flow). Most of the ~14 failed links since 2026-11-14 ran 9 to 12 h before failing.
- A 256-PE SWG-long build failed routing with 489,713 overlaps. The per-PE max-tracker logic bloated the block;
  cutting it (block 64.3k → 52.5k LUT) made 256 PEs routable.
- Earlier (2026-11-14): a routed CU copied to SLR1 with RapidWright ran exact on the card at 185 MHz (190 before
  stamping). The flow works, but the fill inside the CU limits the clock, so stamping was parked.

**Fast flow (`notes/flow/FAST_FLOW.md`).** Relinks now start from the stored `.xo` (link only), use a persistent
IP cache (synthesis 69 → 2 min for an unchanged `.xo`), can stop after placement (`STOP_AT=place`) to read the
congestion table, and can resume with `v++ --from_step`. Submit to start of placement went from 2 h 03 to 28 min.
Placement itself still takes about 2.5 to 3 h for 40 engines.

---

## 8. Correctness methodology

- **Oracle:** an independent C++/Python model of each DP-HLS kernel (`tools/nw_ref.py` and per-algorithm
  references) computes the exact expected output: end cell and full traceback path, with DP-HLS's tie-breaking
  rules and fixed-point widths.
- **Every hardware run is compared to the oracle** on the same pairs: 10,000 mixed-length pairs, edge cases (empty,
  1-letter, all-match, all-mismatch, maximum length), and 100,000 full-length pairs for throughput. A single
  mismatch disqualifies a number.
- **C simulation** of every new kernel variant runs against the oracle before any 4–6 hour chip build.
- **Smith-Waterman-Gotoh:** the host trim result is checked against a separately written Gotoh scorer: 0
  mismatches on 34,000 outputs per build.
- **Long reads:** every tile of the tiled 10 kb runs was checked against the oracle (1.28M tiles at 256 bp, 0
  mismatches); the stitched alignment is then scored against a full-read DP for quality.
- **Known broken build, excluded:** local affine r3 at NB2 × NK4 gives mismatches on hardware though csim passed;
  recorded, not debugged.

---

## 9. Tile size and what metric actually matters

### 9.1 How long reads are aligned

A block aligns one tile. A 10 kb read is aligned as a chain of overlapping tiles (GACT-style): align one tile,
keep the path up to the overlap (128 letters), start the next tile from there. Our host driver
(`tools/tile_driver.py`) does this, sending the next tile of every unfinished read to the card each round. The
headline numbers in Section 6 are single tiles; the long-read numbers below include stitching.

### 9.2 GCUPS vs reads per second

- **GCUPS** measures hardware speed on a fixed amount of work (full T × T matrices). It is the right number for
  "our hardware is faster than theirs at the same tile size".
- **Reads per second (or bases aligned per second) at a stated accuracy** is what users care about. Tile size
  changes the work per read:

| Tile size T | Tiles per 10 kb read | Cells per read |
|---|---|---|
| 256 | 78 | about 5M |
| 1,024 | 12 | about 13M |
| 2,048 | 6 | about 25M |
| (no tiling) | 1 | 100M |

So smaller tiles do much less work per read, and can align reads faster even at lower GCUPS. GCUPS and reads/s
only give the same ranking when the tile size is fixed.

### 9.3 Accuracy vs tile size (measured in software; 10 kb synthetic reads, overlap 128, linear scoring)

Accuracy is defined as **score loss**: (optimal full-read DP score − stitched tiled score) / optimal. 0 % means
tiling found an alignment as good as the best possible. "Optimal" means the best DP score, not biological truth.

| Read type | T = 256 | T = 512 | T = 1,024 | T = 2,048 |
|---|---|---|---|---|
| Sequencing noise only (5–30 % errors, small indels) | 0 % loss, all reads optimal | 0 % | 0 % | 0 % |
| + five 20–100 bp indels per read | median **9.8 %**, max 64 %; 4 % of reads optimal | median 0.23 %, max 7.4 % | median **0**, max 1.2 % | median **0**, max 2.0 % |
| + five 50–400 bp indels per read | median 52.8 % | median 31.8 % | median 15.3 %, max 68 % | median **2.6 %**, max 16 % |

Small tiles fail on large indels because each tile must end at its corner and tiles overlap by only 128 letters:
a gap larger than the tile pushes the path off course, sometimes for the rest of the read. Harsher gap penalties
make T = 2,048's worst case 8 % instead of 2 %.

### 9.4 Speed vs tile size (10 kb reads)

| T | Measured reads/s (on card, every tile checked) | *Estimate* with this week's improvements |
|---|---|---|
| 256 | 17.3k (bin 64 blocks, old design) | about 40k (3.16M tiles/s ÷ 78 tiles/read), before stitching overheads |
| 1,024 | 12.3–13.3k (converted from the plain benchmark: bin 16 blocks 147k tiles/s; r3 133k; old design) | about 25–28k if 32 blocks route (unbuilt) |
| 2,048 | 7.1k (r3 16 blocks, old design); bin 5.7k | ~20.7k (projected from 124,361 tiles/s, r3 16 blocks, 2 cells per PE) |

On the earlier 64-block run the round-based driver cost about 15 % against the plain benchmark, so the estimates
above are upper bounds.

### 9.5 What accuracy is acceptable depends on the task

| Task | What must be right | Enough (from our tests) |
|---|---|---|
| Read mapping / counting | Location; small score loss fine | T = 256 (fastest) |
| Small-variant calling (SNPs, short indels) | Exact local alignment | T = 256 for clean reads; T ≥ 1,024 if 20–100 bp indels occur |
| Structural-variant calling | Large gaps placed correctly | T = 2,048, and even that is not perfect |
| Assembly / polishing | Near-optimal, consistent | T = 1,024–2,048 |

Widely used tools (minimap2 with banding and z-drop) also accept heuristic losses; their bar is "rarely matters in
practice", judged on real data. **We have not yet tested real genomes or real variant-calling pipelines**, so the
acceptability column is judgement, not measurement.

### 9.6 Where r3 fits

- r3 only helps when pointer memory limits the block count: at PE128, roughly tiles above 1.5 kb.
  - At 2,048 bp it gives 20 blocks vs 16 (+17 % throughput).
  - At 1,024 bp, logic and routing limit both designs to about 32 blocks (*estimate*), so r3 adds nothing.
- Large tiles are exactly what workloads with large indels or structural variants need (Section 9.3), and what
  production long-read tools use: GACT-X uses 1,920, and the minimap2 F1 port peaks at 4,000.
- So: **for mapping and short-indel workloads, small tiles win and r3 is irrelevant; for workloads that need large
  tiles, r3 gives about 17–25 % more reads/s at the same accuracy.**

### 9.7 Metrics others report

GPU and score-only Smith-Waterman work reports GCUPS. Traceback accelerators (Darwin/GACT, GACT-X, TALCO, DP-HLS)
report alignments/s or bases aligned/s, speedup over CPU tools, throughput per watt and memory footprint. Our
reporting follows both: GCUPS for same-tile hardware comparisons, reads/s and score loss for long reads.

---

## 10. Comparison with published designs (with caveats)

- **No published design matches this setting:** U50, 2,048² full matrix, full on-chip traceback, measured on the
  board. Directly comparable: only stock DP-HLS, which we measured ourselves.
- **DP-HLS paper numbers** (global linear 3.51M aln/s ≈ 230 GCUPS, affine 2.85M ≈ 187 GCUPS, two-piece 1.06M) are
  at 256 bp, derived from co-simulation cycles × clock on AWS F1, excluding host transfers. Our measured 256 bp
  global linear is now 3.16M aln/s on a smaller FPGA (U50 872k LUT vs VU9P about 1.18M LUT), including launch
  costs (kernel time) but not host transfers.
- **Score-only references:** AMD Vitis Smith-Waterman 267 GCUPS at 300 MHz on U200 (score only, no traceback); an
  HBM2 FPGA Smith-Waterman at about 429 GCUPS (paywalled, traceback unconfirmed). Our 521.6 GCUPS includes full
  traceback.
- **Algorithmic competitors skip cells:** TALCO-XDrop (about 20k aln/s of 10 kb reads, ~200 Mbp/s, from cycle
  counts on F1) and WFA-FPGA (823–1,252 "SWG-equivalent" GCUPS on VU37P) do not compute the full matrix and are not
  bit-exact against full DP. They are a different product: faster per read on low-error data, approximate by
  design. r3 is a storage technique and could be combined with banded or X-drop tiles; we have not tried this.
- **External comparison report** (`COMPARISION_AND_FIXES_REPORT.md`, written outside this project) ranked us at the
  top of board-measured full-matrix results at 2 kbp but 3–5× behind skip-cell designs in bases/s. Our review:
  it ignored our tiled 10 kb results (7.1k reads/s measured at T = 2,048, 11.4–17.3k at T = 256), which narrows the
  gap to TALCO to roughly 1.3–2×. It also assumed a free URAM margin (about 23 stores) that the 72-bit column and
  power-of-two rules do not allow (20 for r3), and a 250–300 MHz clock that no build supports.
- **Lembas (ISCA 2026)** runs tiled Smith-Waterman-Gotoh with traceback on 2× U50. Only the abstract was read;
  this must be checked before claiming a first on U50.

---

## 11. Novelty (NOVELTY.md §1)

| Contribution | Verdict |
|---|---|
| r3: radix-3 packing of traceback pointers into wide URAM words, crossing a column boundary | **Novel combination.** Trit packing is textbook (used in ternary neural nets); no aligner found storing pointers in base 3 |
| Affine flag relocation with a proved exactness condition, combined with r3 | **Novel combination** |
| Two-piece reachability analysis (39 of 80 states) with separable radix packing | Partially novel (Wu et al. 2021 has a denser code, but we found it is not bit-exact under DP-HLS rules: 11 % of natural pairs diverge) |
| Liveness pruning with overlapped CPU fallback | Novel combination (superseded at 2,048 bp) |
| r3 + cycle cuts + TB_II=2 + trim in one DP-HLS kernel | Novel combination |
| bin merging, cycle cuts, TB_II=2, event loop, multi-batch calls, double buffering | Known techniques; our contribution is the measured effect |

"Not found" means our search found no prior use, not proof that none exists.

---

## 12. Negative results and surprises

- **256-PE blocks** at 2,048 bp fail routing on U50, with and without cuts.
- **r3 at short tiles:** no gain where memory does not bind; at 64 blocks with cuts the clock collapsed to 51 MHz.
- **Smith-Waterman:** r3 + origin tracking is logic-bound (−19 % vs bin).
- **Banded two-piece:** logic-bound at every minimap2 band ≤ 500; r3 buys nothing.
- **HLS dataflow did not overlap loop iterations;** explicit ping-pong was needed for double buffering. Even then,
  1.65× per block lost to +48 % logic and a 177 → 123 MHz clock drop at 32 blocks.
- **64 blocks at 256 bp** (with cuts and multi-batch) fail routing; 48 is the maximum.
- **Measurement bias:** the original host's 4-runs-in-flight setting starved CUs and cost up to 3× on multi-CU
  builds; fixed and all affected runs redone.
- **Non-power-of-two blocks per CU** break DP-HLS's wide memory ports (5–7× slower I/O), which is why block
  counts are quantised (16, 20, 24, 32, 48 …).
- **r3's decode on the traceback loop** is the one place it costs timing: a ROM decoder forced II=2, and at
  ≥ 93 % URAM fill the traceback recurrence sets the clock (hence TB_II=2).
- **Per-call floor:** the U50 + XRT setup sustains only about 118k kernel calls/s card-wide (about 15 µs or 2.7k
  cycles fixed cost per call). DP-HLS's co-simulated 3.51M aln/s at 256 bp assumes this cost away; multi-batch
  calls are what finally remove it.
- **HLS widening of memory ports** depends on N_B being a power of two; otherwise I/O is 5–7× slower (see below).
- **Vivado tool behaviour:** it places r3's narrower words in BRAM and bin's in URAM at some sizes; that is a pool
  swap, not an area saving.

## 13. Bugs found in stock DP-HLS (to report upstream)

- **Two-piece affine** does not build as published: HLS stall and an uninitialised traceback state.
- **Local affine** never writes its stop pointer (the stop code is dead code), so the traceback runs to the matrix
  edge instead of stopping at the local start. Our host trim restores true Smith-Waterman-Gotoh output.
- **Default linear scoring** is degenerate (ties make the problem trivial); we use match 2, mismatch −3, gap −1.

## 14. Threats to validity and recorded biases

- **One place-and-route run per chip point.** Clocks vary ±10 MHz between runs, which moves r3/bin ratios by about
  ±8 %.
- **Synthetic data.** Pairs and reads are generated (random references, PBSIM2-like error profiles). Accuracy
  numbers need real genomes with repeats and affine scoring.
- **Unbuilt arms.** Some "best without r3" points lack an optimization that the r3 arm has (two-piece bin with
  cuts + II2; relocation + cuts on either arm; semi-global affine bin), so a few ratios may shrink.
- **Energy** comparisons are dominated by board baseline power; above-idle differences are within ±6 %.
- **Literature numbers** come from papers' own setups (co-simulation, different boards, score-only). Several
  citations were not re-checked.
- **Selection:** r3 was the project's main idea, so effort went into making r3 builds work. To counter this, the
  bin arm received every applicable optimization (including trim, which helps only bin), and both arms use the
  same host and protocol.

## 15. Next steps

1. Re-run the 10 kb long-read driver with the new 256 bp design (projected ≈ 40k reads/s before driver overheads),
   and build a 1,024 bp design (likely the best accuracy/speed trade-off for reads with medium indels).
2. Build the missing non-r3 arms (two-piece bin + cuts + II2; relocation + cuts) so every ratio is final.
3. Test on real reads (real reference with repeats, affine scoring) for calibrated accuracy.
4. Read Lembas (ISCA 2026) in full before any "first on U50" claim; report the DP-HLS bugs upstream.
5. Explore r3 inside banded / X-drop tiles (TALCO-style), where tiles are large and pointer memory still binds.
6. Low priority: double buffering only pays if its buffer logic shrinks (BRAM-bound input buffers, one copy path
   per CU); at the current +48 % logic per block every routable block count lands below 3.16M.

---

## Glossary

- **NW / Needleman-Wunsch:** global alignment, linear gaps. **SW / Smith-Waterman:** local alignment.
- **Affine gaps (Gotoh):** opening a gap costs more than extending it; needs three score layers per cell.
- **Two-piece affine:** two affine gap models, the cheaper one wins (as in minimap2).
- **Semi-global:** end gaps on one sequence are free.
- **Indel:** an insertion or deletion; a stretch of letters present in one sequence and missing from the other.
- **Traceback pointer:** per-cell record of which move won; followed backwards to recover the alignment.
- **GCUPS:** giga cell updates per second. **aln/s:** alignments per second. **aln/J:** alignments per joule.
- **URAM / BRAM:** on-chip RAM blocks (URAM 288 Kb, 72 bits wide; RAMB36 36 Kb). **LUT:** basic logic cell.
- **HBM:** on-package high-bandwidth DRAM (32 channels on U50).
- **Block / CU / PE / strip / tile:** see Section 2.3.
- **bin / r3:** binary-merged pointer words vs radix-3 packed words.
- **Bit-exact:** identical output to the oracle on every pair.

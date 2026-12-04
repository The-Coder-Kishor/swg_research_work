# Results

All numbers in this file were measured on one AMD Alveo U50 card. Every alignment returns its **full traceback**
(the alignment path plus end cell), and every reported run is **bit-exact** against a software reference.

## How to read the numbers

- **GCUPS** = alignments per second × L × L / 10⁹, where L is the read length (2048, 256 or 150). The whole L × L
  matrix is counted; there is no banding or skipping.
- **aln/s** is kernel throughput: the time around the kernel calls only. Inputs are already in the card's HBM, and
  outputs are read back after the timed window. End-to-end figures, which include PCIe transfers, are given separately
  where they matter (NW short).
- **Exact** means that for every pair, the traceback path and end cell match the oracle (`tools/`). On top of that,
  the output of every timed pass is compared with the checked warm-up pass ("every-pass check"). All reported rows
  have 0 mismatches and 0 bad passes.
- **Scoring.** Match/mismatch/gap for linear gaps; match/mismatch/gap-open/gap-extend for affine gaps, with a gap of
  length k costing open + k·extend. *Run-time scoring* means the penalties are kernel arguments, so one bitstream
  serves any scoring in range. *Fixed scoring* means the penalties are compiled into the bitstream; those rows are
  kept in a separate table.
- **Clock.** The "card MHz" column is the clock the card actually runs. The U50's clock generator only takes 5 MHz
  steps and rounds the bitstream's requested clock down to one, which we confirmed on the card. The timing-signed
  clock is listed for reference.
- **Pairs per call.** Pairs per kernel call (KB) is stated per row; large calls amortise the per-call overhead.

## 1. Main matrix — run-time scoring, full traceback

| | Long reads (2048 × 2048) | Short reads (256 × 256) |
|---|---|---|
| **NW** (global, linear gap) | **1,867.4 GCUPS** — 445,212 aln/s | **2,968.1 GCUPS** — 45.29 M aln/s |
| **SWG** (local, affine gap) | **459.9 GCUPS** — 109,653 aln/s (2/−3/−2/−2); 448.4 at 2/−3/−2/−1 | **591.8 GCUPS** — 9.03 M aln/s |

| Cell | Design (source tree) | Parallelism | Card MHz (signed) | Pairs/call | Speed-up vs stock DP-HLS |
|---|---|---|---|---|---|
| NW long | `dphls_lclk` | 20 blocks × 256 PEs, radix-3 traceback store | 245 (245.2) | 64 | 99.5× (stock 4,476 aln/s) |
| NW short | `dphls_short4_clk` | 40 engines × 256 PEs | 300 (300) | 5,000 | 53.5× (stock 846,549 aln/s, older host) |
| SWG long | `dphls_swg_ms_clk` | 8 blocks × 256 PEs, merged strips | 240 (240.6) | 16 | 66.6× at 2/−3/−2/−1 (stock 1,605 aln/s) |
| SWG short | `dphls_swg_pe_s3` | 8 engines × 256 PEs, 2 pair streams each | 295 (298.3) | 1,250 | – |

Results: `results/nw_long`, `results/nw_short`, `results/swg_long`, `results/swg_short`. NW short was card-tested
at 2/−3/−1. SWG short was card-tested at 2/−3/−2/−1, 2/−3/−2/−2, 3/−1/−1/−1 and BWA-MEM 1/−4/−6/−1 (583.3 GCUPS
on the 290 MHz build; see `results/swg_short_bwamem_scoring`).

## 2. Fixed-scoring table

Here the scoring is compiled in, giving one bitstream per scoring scheme. Each row is compared with the run-time cell
of the same algorithm and length at the same scoring.

| Row | Scoring | GCUPS (aln/s) | Design | Card MHz | vs run-time cell |
|---|---|---|---|---|---|
| SWG short | 2/−3/−2/−1 | **831.6** (12.69 M) | `dphls_swg_fix`, 12 engines × 256 PEs | 290 | +42.8 % |
| SWG short | 1/−4/−6/−1 (BWA-MEM) | **725.1** (11.06 M) | `dphls_swg_fix`, 10 engines (5 × 2) | 290 | +24.3 % |
| SWG long | 2/−3/−2/−1 | **458.3** (109,269) | `dphls_swg_ms_fix`, 8 blocks × 256 PEs | 245 | +2.2 % aln/s, +33 % aln/J (34.1 W vs 44.3 W) |
| NW long | 2/−3/−1 | no gain over run-time | a constant-table cell was built and gated; it saved 7 % LUT but placed worse | – | run-time cell (1,867.4) is best |

The fixed-scoring SWG cell narrows its internal score fields to the exact range of the compiled scoring and drops the
scoring broadcast. That makes each engine smaller, so 12 engines fit where the run-time cell fits 8. The BWA-MEM
version needs wider fields; with 12 engines it closed at only 220 MHz, so it uses 10 engines in smaller compute units
at 290 MHz. For SWG long the same idea
cuts the compute unit by 25 % in LUTs. The traceback store's URAM still caps the design at 8 blocks, so the gain
comes from one clock step and lower power. Results: `results/fixed_swg_short_*`, `results/fixed_swg_long_2_3_2_1`.

## 3. Side rows

| Row | GCUPS (aln/s) | Design | Card MHz | Notes |
|---|---|---|---|---|
| Semi-global, linear, 2048 bp | **1,756.9** (418,867) | `dphls_sg_dec3`, 20 blocks × 256 PEs, radix-3 | 225 | 97.3× stock |
| Global affine (Gotoh), 2048 bp | **676.7** (161,340) | `dphls_ga_ms2_s2`, 12 blocks × 256 PEs, radix-3, merged strips | 245 | 101.0× stock |
| NW, 150 bp | **2,038.1** (90.58 M) | `dphls_short150_clk`, 48 engines × 160 PEs | 325 | clock lifted above the 300 MHz platform target |
| SWG, 150 bp | **368.0** (16.36 M) | `dphls_swg_short150`, 10 engines × 160 PEs | 270 (273) | 3 scorings exact |

## 4. End to end (NW short, PCIe included)

The NW-short kernel is so fast that the PCIe link becomes the bottleneck. With 1 byte per base in and one byte per
path step out, end-to-end throughput was 8.29 M aln/s serial and 11.02 M aln/s with transfers overlapped. The
packed-I/O variant (`dphls_short4_io` plus `host/host_gl_io_evloop.cpp`) sends bases as 2 bits and path codes packed,
so about 264 bytes move per pair instead of 1,038:

| 32-engine chip, 300 MHz | kernel | end-to-end serial | end-to-end overlapped |
|---|---|---|---|
| unpacked (host-only overlap) | 36.4 M | 8.29 M | 11.02 M (13.87 M at KB 250) |
| packed 2-bit I/O | 36.5 M | **17.23 M** | **23.28 M** (**27.75 M** at KB 250) |

Results: `results/nw_short_packed_io`.

## 5. What made the difference (short version)

- **Traceback storage.** Stock DP-HLS keeps one BRAM bank per PE. At 2048 bp that fills the chip with two blocks.
  Packing all PEs' pointers into one wide URAM word (binary), or three per byte-group (radix-3), lets 8 to 20 blocks
  fit.
- **Difference cells.** Scores are stored as small differences between neighbouring cells instead of full scores, so
  each PE is narrower and faster. Each PE also computes two cells per cycle.
- **Free-running fill and traceback.** For short reads, each engine's fill and traceback ("walker") run as independent
  free-running tasks with streaming hand-off, so neither waits for the other.
- **Long-read traceback engines.** A "chasing store" lets traceback start while the matrix is still being filled. A
  banked sidecar and a counter-based decider (DEC3) shorten the critical paths.
- **Merged strips (SWG long, global affine).** A 2048-wide matrix is processed as 256-wide strips. Merging them into
  one fill loop pays the pipeline skew once per alignment, not once per strip, saving 10 % of cycles.
- **Clock work.** We profiled the routed critical paths and fixed them one at a time: register look-ahead, staged
  walkers, wide output ports, per-task reset ties. We also relinked with post-route physical optimisation, which
  gained one 5 MHz step on NW long, semi-global, global affine and SWG short. Where a chip had already met the 300 MHz platform
  target, it was retimed at 3.0 ns and its clock stamp raised to the timing-signed value (325 MHz on the 150-bp chip).
- **Batching and balancing.** Many pairs go into each kernel call, and calls are spread evenly over the compute units
  (`--kb-balance`).

## 6. Caveats

- SWG rows are exact against DP-HLS's local-affine semantics. Strict Smith-Waterman-Gotoh also needs a short host-side
  trim of the path; the trim is not in the timed path, and it matters only for scorings such as 3/−1/−1/−1.
- Scores are checked in C simulation. The short-read and SWG kernels return paths and end cells, not a score column.
- Inputs are random pairs, plus mixed, edge-case and simulated-long-read (pbsim) sets for exactness. Real reads with
  long indels can take longer tracebacks.
- Energy figures (aln/J) come from a sustained 20–60 s run of the same bitstream (`*.power.txt`, `power_w_mean` in the
  JSON).

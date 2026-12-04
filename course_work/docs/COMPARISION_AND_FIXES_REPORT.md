# Alveo U50 Alignment-with-Traceback: Where Your Design Stands and How Much Is Left

At L=2048 with full-matrix traceback, your U50 design (284.9 GCUPS / 67,915 aln/s for global linear, 102.8 GCUPS for global affine) is the fastest board-measured full-matrix-with-traceback FPGA result at that length that I could find in public literature. It is still about 3–5× behind the best published *useful-work* throughput (bp aligned/s) for long reads, because the leading designs no longer compute the full matrix. X-drop/TALCO tiling and WFA-based accelerators win by skipping cells, not by computing each cell faster.

## TL;DR

- **Like-for-like (full matrix + traceback, L=2048), you are at the top of public results.** Stock DP-HLS on your board does 18.8 GCUPS; you do 284.9 GCUPS, about 76% of your 20×128 PE × 146 MHz peak of 373.8 GCUPS. Score-only references on similar fabric land between 267 GCUPS (AMD Vitis Smith-Waterman, 300 MHz) and ~429 GCUPS (HBM2 block-systolic SW). Your board-power efficiency (12.7 GCUPS/W) is close to CUDASW++4.0's best H100 figure (15.7 GCUPS/W, score-only). Your short-read result (109.9 GCUPS at 256 bp) is about half of DP-HLS's own co-simulated F1 figure (≈230 GCUPS) because you are launch-bound.
- **Headroom left inside the full-matrix approach is about 1.5–2.2× at L=2048 and 2–4× at L=256.** The sources are Fmax (146 → 250 MHz is 1.7×), pipeline fill/drain and traceback overlap (~7–10%), and, at 256 bp, removing per-call launch overhead by batching many pairs per invocation. Your URAM capacity caps full-matrix L=2048 at ~23 concurrent alignments (19.6 MB / 839 KB), so more blocks need traceback that is either spilled to HBM or recomputed.
- **The big lever (4–20× in bp/s for long reads) is algorithmic: banded/X-drop with TALCO-style convergence tiling, or WFA.**
  - TALCO (Walia et al., HPCA 2024) reports TALCO-XDrop on an AWS F1 VU9P at "roughly 20,000" alignments/s of 10 kbp reads at 15% error (~200 Mbp/s). Your global affine at 2 kbp is ~50 Mbp/s.
  - WFA-FPGA reports 823–1,252 SWG-equivalent GCUPS per VU37P.
  - DP-HLS's own HPCA 2026 paper concedes its global-affine kernel is 10.6–21.3× less iso-LUT efficient than WFA-FPGA.

## Key Findings

1. **Almost every published "fast" FPGA alignment number is score-only, derived from simulation or co-simulation, or quoted as SWG-equivalent (WFA).** Board-measured full-matrix-with-traceback numbers at 2 kbp are rare. Yours are directly comparable only to stock DP-HLS (which you measured yourself) and loosely to GACT/GACT-X.
2. **DP-HLS's published throughput comes from co-simulation on AWS F1 (VU9P) at 256 bp and excludes host transfer.** The HPCA 2026 version says throughput "was estimated using the number of clock cycles from the co-simulation step… along with the maximum achievable frequency," spot-checked on F1 for three kernels. Their 3.51M aln/s global linear (≈230 GCUPS) and 2.85M aln/s global affine (≈187 GCUPS) are upper bounds. Don't expect your board-measured numbers to match them until launch overhead is fixed.
3. **Traceback memory, not logic, is the binding resource at L=2048.** 544 URAMs × 36 KB = 19.6 MB. One 2048² matrix at 1.6 b/cell is 839 KB, so ~23 matrices fit at most (~18.6 at 2 b/cell). Radix-3 packing is what let you reach 20 blocks; pointer compression alone has little left to give.
4. **Traceback is expensive on every platform.**
   - On GPU, G3SA reports that AGAThA fell to a 4.06× geomean speedup once it wrote a naive 4-bit direction matrix. G3SA's gridded (checkpoint/recompute) traceback recovered 2.47× over that.
   - Many FPGA designs (WFA-FPGA long-read mode, WFAsic, BSW, Darwin-WGA) push full CIGAR expansion or traceback to the CPU.
5. **Launch overhead is a documented killer.** The GACT-X-in-minimap2 port on F1 (Teng et al., Applied Sciences 2023) measured a constant ~500 µs host↔FPGA overhead. As a result, "the performances for ksw and GACT-X meet only for sequences larger than 1000 bases." With a 4,000-base tile it gave a 1.68× speed-up over minimap2's ksw; the abstract cites up to 1.91×. Your ~4–6 µs per call is far better, but at 256 bp it is still the bottleneck.

## Reference Comparison Table

How to read it:
- GCUPS = aln/s × L² for full-matrix designs; bp/s = aln/s × L.
- "SWG-equiv" means the cells a full Smith-Waterman-Gotoh would need. WFA computes far fewer.
- M = measured on the board; C = derived from co-simulation or cycle counts; E = ASIC estimate.

| Work | Device | Algorithm / gap | Length / tile | Traceback | Reported | Normalized | M/C/E |
|---|---|---|---|---|---|---|---|
| **Yours** | Alveo U50 | NW linear, full matrix | 2048 | Yes, on-chip URAM | 67,915 aln/s, 146 MHz, 20×PE128 | 284.9 GCUPS; 139 Mbp/s; 12.7 GCUPS/W | M |
| Yours | Alveo U50 | Global affine (Gotoh) | 2048 | Yes | 24,518 aln/s | 102.8 GCUPS; 50 Mbp/s | M |
| Yours | Alveo U50 | Two-piece affine | 2048 | Yes | 13,710 aln/s | 57.5 GCUPS; 28 Mbp/s | M |
| Yours | Alveo U50 | NW linear | 256 | Yes | 1.68M aln/s | 109.9 GCUPS (launch-bound) | M |
| DP-HLS stock (your build) | Alveo U50 | NW linear | 2048 | Yes | 4,476 aln/s | 18.8 GCUPS | M |
| DP-HLS #1 (Cao/Gupta et al.) | AWS F1 VU9P | NW linear | 256 | Yes | 3.51M aln/s, 250 MHz, (64,16,4) | ≈230 GCUPS | C |
| DP-HLS #2 | AWS F1 VU9P | Global affine | 256 | Yes | 2.85M aln/s, 250 MHz | ≈187 GCUPS | C |
| DP-HLS #4 | AWS F1 VU9P | Local affine | 256 | Yes | 2.71M aln/s, 250 MHz | ≈178 GCUPS | C |
| DP-HLS #5 | AWS F1 VU9P | Two-piece affine | 256 | Yes | 1.06M aln/s, 150 MHz | ≈69.5 GCUPS | C |
| DP-HLS #12 | AWS F1 VU9P | Banded local affine | 256 | No | 4.77M aln/s, 200 MHz | — | C |
| AMD Vitis Genomics SW | Alveo U200 | SW (linear, score) | — | Appears score-only | 267 GCUPS, 300 MHz, 172k LUT | ceiling reference | Vendor doc |
| AMD Vitis PairHMM | Alveo U250 | PairHMM | — | No | 40 GCUPS, 237 MHz, 1,610 DSP | — | Vendor doc |
| Ben Abdelhamid & Yamaguchi (ARC 2020, LNCS 12083) | HBM2 FPGA (likely U280) | SW, HLS | — | Not confirmed (likely score-only) | 429.39 GCUPS @ 7.68 GCUPS/W; alt. config 316.73 GCUPS @ 8.86 GCUPS/W | — | M (abstract) |
| HAVAC (BMC Bioinf. 2024) | Alveo U50 | pHMM SSV (ungapped, score) | — | No | 1,739 GCUPS | U50 trivial-cell ceiling | M (kernel) |
| SWIFOLD | Intel Arria 10 (OpenCL) | SW long DNA | long | No | avg 125, peak 270 GCUPS | — | M |
| Rucci et al. | Intel Stratix V | SW long DNA | long | No | up to 114 GCUPS, <25 W | — | M |
| Darwin-WGA GACT-X | AWS F1 VU9P | Affine + X-drop, tiled | tile 1920, O=128 | Yes (pointers to SW) | 4.6K tiles/s, 2×32 PE, 150 MHz | 14.6 MB/s | M |
| TALCO-XDrop (HPCA 2024) | AWS F1 VU9P | Affine X-drop, convergence tiling | 10 kbp, 15% err | Yes (per tile on HW) | ~20,000 aln/s, 32×16 PE, ~119 MHz | ~200 Mbp/s | C |
| TALCO-WFAA | AWS F1 VU9P | WFA-adaptive tiled | 10 kbp | Yes | ~6,000 aln/s, 16 arrays, 166 MHz | ~60 Mbp/s | C |
| TALCO-XDrop ASIC | 45 nm, 400 MHz | X-drop | 10 kbp | Yes | ~134k aln/s (6.7× F1) | ~1.3 Gbp/s | E |
| WFA-FPGA (FPL'21 / FGCS'23) | 1–2× VU37P (ADM-PCIE-9H7), 200 MHz | WFA gap-affine | 100–300 bp | Compact CIGAR on FPGA | 1,251.7 (1 FPGA) / 2,073.7 (2) SWG-equiv GCUPS | — | M (incl. transfers) |
| WFA-FPGA long | VU37P | WFA | 1K–50K | Raw backtrace → CPU | 823.1 (1 FPGA) / 1,519.8 (2) SWG-equiv GCUPS | — | M |
| WFAsic (ICPP 2023) | GF22FDX, 1.1 GHz, 312 mW | WFA | 10 kbp | With / without backtrace | 61 / 390 SWG-equiv GCUPS | ~1,170–3,960 aln/s (derived) | E |
| GACT (Darwin) | 64 PE @ 1 GHz | Affine, tiled | 1–10 kbp | Yes | 55,556 → 6,289 aln/s (1→10 kbp) | — | E |
| GenASM | 64 PE @ 1 GHz | Bitap edit distance | 1–10 kbp | Yes | 236,686 → 23,669 aln/s, 101 mW | — | E |
| ksw2z-fpga (Zeni) | Alveo U250 | ksw2 extz | 256 | Not stated | 4.94× vs Xeon 8167M | — | M |
| GACT-X in minimap2 (Teng 2023) | AWS F1 | GACT-X | tile 4000 | Yes | 1.68× vs ksw at tile 4000 (abstract: up to 1.91×); ~500 µs fixed overhead | — | M |
| CUDASW++4.0 | H100 | SW protein, DPX | DB scan | No | 5.71 TCUPS; 15.7 GCUPS/W | — | M |
| AnySeq/GPU | A100 | Local affine | long reads | Yes | up to 757 GCUPS (score-only up to 3.3 TCUPS) | — | M |
| AGAThA / G3SA | GPU | minimap2 guided | long | Naive vs gridded TB | 4.06× → +2.47× with gridded TB | — | M |
| Parasail | 2× Xeon E5-2670 (24 core) | Striped SW | 375-res query | Score | 136 GCUPS | CPU ceiling (old) | M |
| Illumina DRAGEN (closed) | FPGA server v4 | Full pipeline | 34× WGS | — | ~30 min FASTQ→VCF | no per-kernel numbers disclosed | Vendor |

## Details

### How your numbers decompose
- **Cell rate.** Peak is 20 blocks × 128 PE × 146 MHz = 373.8 GCUPS; you achieve 284.9, which is 76% efficiency.
- **Cycle overhead.** Ideal wavefront cycles for 2048² on 128 PEs are ≈ 32.8k. Your ~40k post-cut cycles imply ~18% overhead from per-chunk fill/drain, ~2.8k cycles of traceback, and I/O. That residual is the most you can recover without raising the clock or the PE count.
- **Bp/s view.** NW 139 Mbp/s, affine 50 Mbp/s, two-piece 28 Mbp/s, banded two-piece (band 500) 29.9 Mbp/s.
- **Banding isn't paying off yet.** Your banded two-piece is barely faster than full-matrix two-piece. That suggests the banded path is limited by LUTs or initiation interval rather than by cell count.

### What the closest competitors do differently
- **TALCO / GACT-X (Turakhia lab, the same group as DP-HLS)**
  - They compute only an X-drop band per tile and keep traceback memory constant.
  - TALCO adds convergence pointers so tiling stays optimal under banding. The TALCO paper notes that "nearly 37% of cells in GACT-X are redundantly computed in the overlapping regions of the tile."
  - On F1 they use many small arrays (32 arrays × 16 PEs) rather than a few big ones.
  - Scaled to U50 by LUT count (VU9P ≈ 1.18M LUT vs U50 872k), ~200 Mbp/s becomes ~150 Mbp/s. That is about 3× your global affine bp/s, on 15%-error 10 kbp reads.
  - Caveat: the figure is derived from cycle counts, and the clock is inconsistent within the paper (TALCO §V states 115 MHz; §I and §VI state 119 MHz).
- **WFA-FPGA (BSC/IBM)**
  - Many small aligners: 40–100 per FPGA for short reads, 14–21 for 10 kbp.
  - Backtrace runs partly or fully on the CPU.
  - Throughput is limited by OpenCAPI bandwidth; for example, 50 aligners saturate the link at 150 bp.
  - Throughput scales with error rate, so it is excellent for low-error HiFi/Illumina reads and weaker at 15–20% error.
  - DP-HLS's own authors measure their affine kernel as 10.6–21.3× less iso-LUT efficient than WFA-FPGA.
- **Score-only systolic SW**
  - Vitis SW (267 GCUPS @ 300 MHz, 172k LUT) implies ~193 LUT per PE-cycle-equivalent. Your design uses ~250–300 LUT/PE including traceback.
  - On a full U50, a lean score-only linear-gap array at 300 MHz could plausibly approach ~1 TCUPS.
  - HAVAC's 1,739 GCUPS for a much simpler ungapped recurrence is the hard U50 ceiling for trivial cells.

### Theoretical ceilings on U50 with traceback (my estimates)
- **Full matrix, L=2048, linear.**
  - Traceback storage caps concurrency at ~23 alignments on-chip.
  - Raising Fmax to 250 MHz and recovering half of the remaining overhead gives ≈ 20 × 128 × 250 MHz × 0.85 ≈ 545 GCUPS (≈130k aln/s), about 1.9×.
  - Doubling PEs per block (PE256) keeps per-block memory constant and is the other path, but it is LUT-bound.
- **Spilling traceback to HBM.**
  - Bandwidth: 67,915 aln/s × 839 KB ≈ 57 GB/s written, plus the same read back, ≈ 114 GB/s total. The AMD U50 product brief gives "316 GB/s peak HBM2 bandwidth, 201 GB/s nominal", so this fits.
  - Access pattern: traceback walks back 1–2 wavefronts per step and DP-HLS addresses wavefronts sequentially, so reads can be streamed in reverse order rather than randomly.
  - Effect: this removes the URAM cap and makes block count LUT-bound. At 2× throughput, though, you would approach the nominal HBM limit.
- **L=256.**
  - Traceback memory per alignment is ~13 KB, so hundreds of alignments fit. The design becomes compute-bound only once launches are amortized.
  - Compute-bound estimate at your clock: roughly 2.5–3.5M aln/s (≈165–230 GCUPS); at 250 MHz, ~4–6M aln/s.

## Recommendations (ranked by expected gain for your design)

1. **Adopt X-drop/adaptive banding with TALCO convergence tiling for long reads.** Expected gain is 4–20× in bp/s at 2 kbp, or about 3× against the best published F1 point.
   - At ±64 diagonals, cells per 2048 alignment drop ~16× and traceback memory falls to ~52 KB, which removes the URAM cap entirely.
   - Restructure as many smaller arrays (16–32 PEs), as TALCO and WFA-FPGA do, since banding wastes PEs in wide arrays.
   - Keep the full matrix only as a fallback for pairs that X-drop terminates.
2. **Batch pairs per kernel call, or use free-running streaming kernels.** Expected gain is 2–4× at L=256.
   - Pass a descriptor list of hundreds to thousands of pairs per invocation, or use ap_ctrl_none/streaming kernels fed from HBM, and return compact CIGARs.
   - This is the single largest fix for short reads, and DP-HLS's co-simulated numbers implicitly assume it.
3. **Raise Fmax to 250–300 MHz.** Expected gain is ≈1.7–2× everywhere.
   - Traceback is only ~7% of cycles, so relax it rather than fight it. Multi-cycle the URAM-read → decode → next-address loop, and interleave 2–4 alignments in one traceback engine so that II=2–4 per alignment still yields ~1 step/cycle in aggregate.
   - Also register URAM cascade outputs and floorplan per SLR.
   - Keep the score datapath narrow, using 4–6-bit difference/relative scoring, as Farrar/Rognes-style approaches and DP-HLS's arbitrary-precision types allow.
4. **Decouple traceback from fill with a pool of extra banks.** Expected gain is ~7–10%. At your 2.8k/40k traceback-to-fill ratio, one traceback engine can serve ~14 fill engines. With ~23 matrix slots on-chip, run, for example, 21 fill engines over 23 banks so fill never waits on traceback.
5. **Spill traceback pointers to HBM, streamed in reverse wavefront order.** This allows up to ~2× more blocks if LUTs allow. Combine it with #3; otherwise the extra blocks won't fit in LUTs.
6. **Use checkpoint/recompute ("gridded", Hirschberg-lite) traceback for affine and two-piece.** This trades compute for memory: store only chunk-boundary score rows and recompute stripes during traceback. G3SA reports 2.47× over naive pointer storage on GPU. On FPGA it mostly helps the URAM-bound affine and two-piece kernels, whose pointers are wider, not linear NW.
7. **Add a WFA (or bit-parallel GenASM/Myers) path for low-error reads.** At HiFi/Illumina-class error rates, WFA-FPGA's reported 1,252 SWG-equivalent GCUPS per VU37P and GenASM's ~4× GACT throughput at 64 PEs show that edit-distance/O(ns) methods dominate. Use DP only for high-error or scoring-critical (two-piece) cases.
8. **Run a score-only prefilter, then trace back only the hits.** The gain depends on workload. In mapping/WGA-style workloads where most candidates are rejected (Darwin-WGA's filter stage dominates runtime), a lean score-only array (approaching ~1 TCUPS on U50) feeding a smaller traceback array is far more efficient than tracing back everything.

**Bottom line on headroom:** within your current full-matrix architecture, expect ~1.5–2.2× at L=2048 (≈430–630 GCUPS) and 2–4× at L=256; beyond that you hit URAM and LUT walls. Order-of-magnitude gains in bp aligned/s require #1 and/or #7.

## Caveats

- **Comparability.**
  - Banded, X-drop and WFA designs either don't report GCUPS or report it as SWG-equivalent.
  - Bp/s and aln/s depend heavily on error rate: TALCO was measured at 15% error, and WFA is much faster at low error.
  - Cross-device comparisons ignore LUT counts: VU9P ~1.18M and VU37P ~1.3M, versus 872,000 for the U50 (AMD U50 product brief).
- **Simulation vs. board.** DP-HLS (all kernels), TALCO on F1, and all ASIC numbers (GACT, GenASM, WFAsic, TALCO ASIC) are derived from cycle counts. WFA-FPGA and your numbers are measured on the board, including transfers.
- **Unconfirmed items.**
  - The Ben Abdelhamid & Yamaguchi paper is paywalled, so its device (likely U280) and traceback support are unconfirmed.
  - The Vitis SW kernel appears to be score-only.
  - ksw2z-fpga traceback support is unclear.
  - The TALCO F1 clock is reported inconsistently: TALCO §V states 115 MHz, while §I and §VI state 119 MHz.
- **Closed source.**
  - DRAGEN discloses only pipeline-level times (~30 min for a 34× genome on server v4), not alignment-kernel throughput.
  - Illumina's on-instrument claim (one 30× WGS about every 4 minutes on NovaSeq X) is a vendor statement.
- **My estimates.** The ceilings, HBM bandwidth figures and headroom multipliers are first-order calculations from your reported cycle counts and public device specs, not measurements.

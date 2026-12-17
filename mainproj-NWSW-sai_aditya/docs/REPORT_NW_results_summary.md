# Needleman-Wunsch (global, affine gap, full traceback) on the Alveo U50: 2.2 TCUPS

All numbers are measured on the card unless marked derived. Raw logs, reports and scripts are in `nw_uram/results/card_2026-11-28_nw14/` and `card_2026-11-28_nw14.txt`.

## 1. Summary

| Quantity | Value |
|---|---|
| Algorithm | Needleman-Wunsch global alignment, affine gap (Gotoh), match +2, mismatch -1, gap open 3, gap extend 1, score and full alignment path returned |
| Device | Alveo U50 (xcu50, HBM), kernel clock 350 MHz |
| Design | 134 systolic arrays of 50 processing elements (6,700 PEs) |
| Throughput, kernel only | **2,307 GCUPS** (R=1) |
| Throughput, end to end with input and output DMA every batch | **2,208.6 - 2,210.6 GCUPS** (R=1, 3 runs) |
| Correctness | 260,000 records checked against the software reference: 0 score mismatches, 0 path mismatches, 0 tag errors |
| Timing | worst slack +0.014 ns, total negative slack 0, hold +0.009 ns |

GCUPS = billions of matrix cells per second, counting every cell of the m x n matrix. Benchmark: 260,000 pairs per batch, 10.4e9 cells (average 40,000 cells, sequences of about 200 bases), input 41.6 MB, output 33.3 MB per batch.

## 2. Problem and target

Global alignment with affine gap penalties needs three matrices (match/mismatch, gap in the query, gap in the reference) and, for the alignment itself, a traceback over stored direction bits. Each cell depends on its left, upper and diagonal neighbours, so cells on an anti-diagonal are independent. The design computes whole anti-diagonals in parallel with a systolic array and keeps the direction bits needed to recover the exact path.

## 3. Architecture

- **Processing element (PE).** Difference-encoded Gotoh PE: the cell state is a 4-bit vertical difference and 2-bit gap codes instead of full scores, so a PE is about half the area of the Smith-Waterman PE (8.6 versus 18.6 slices per PE at chain level). No clamp and no best-score tracking are needed for global alignment. Each PE writes a 4-bit direction word per cell.
- **Array.** 50 PEs in a chain; a query of m bases is processed in ceil(m/50) stripes (up to 4, so m up to 200), the reference of n bases (up to 256) streams through. Boundary conditions for the global case are applied per stripe. The score is the sum of the last-stripe tap values minus (m + 2).
- **Traceback memory.** One 200-bit word per reference column holds the direction bits of all 50 PEs: stored in URAM for 128 arrays and in BRAM for 6 arrays, double-banked so the next pair computes while the previous one is traced back.
- **Traceback walker.** A hardware walker starts at the corner (m, n) and follows the direction bits to the origin, emitting one operation per step. It holds the current column word in a register, so a diagonal or horizontal step takes 3 cycles and a vertical step 1 cycle; boundary gaps are emitted automatically when a coordinate reaches 0.
- **Drain overlap.** The next pair starts as soon as the last stripe of the previous pair has been fed in, instead of waiting for the chain to drain. In simulation this raises array busy time from 90.5% to 97% of PE cycles.
- **Input.** 256-bit stream. A pair is a header beat (sizes, tag and the first query stripe) followed by two query stripes per beat and the reference at 128 bases per beat: 5 beats for a 200 x 195 pair.
- **Result path.** Each array returns a 1,024-bit record (tag, score, operation count, up to 480 operations). Records are collected in groups of 8 arrays and sent to the output stream, one result every 4 cycles, which equals the width of the 256-bit collection bus; a 16-deep result FIFO feeds the 512-bit output stream.
- **Memory movers.** HLS read mover (input, HBM banks 0-1) and write mover (output, HBM banks 2-3) with 64-beat bursts and 32 outstanding transactions; input and output use separate HBM banks so DMA in and out do not contend.

## 4. Implementation

- Vivado/Vitis 2025.1, platform xilinx_u50_gen3x16_xdma_5_202210_1.
- Flow: kernel packaged from RTL, linked with a 350 MHz kernel clock (period 2.857 ns), BRAM-array placement block for the 6 BRAM arrays, post-route physical optimisation.
- Resource use (routed): CLB 97.0% (105,591 of 108,840), CLB LUTs 66.5% (579,139), CLB registers 34.3% (596,760), BRAM tiles 27.4% (368.5), URAM 60.6% (388), DSP 4.
- Timing closed at 350 MHz: worst slack +0.014 ns, 0 failing endpoints.
- Build time 2 h 55 min on one cluster node.

## 5. Verification

- RTL simulation: 19 vector sets at P = 50 with 256-bit input (boundary sizes from 1 to 200, short pairs, edge pairs, random and mutated sequences), with input and output stalls, URAM and BRAM variants, 4 to 134 arrays, and a 1,000-pair run at 128 arrays; all match the C reference bit for bit in score and path.
- Card: the R=1 output (260,000 records, 65,000 pairs x 4 repeats) is checked by `nw_host_tool checkbinx` against the software alignment for every pair: 0 score mismatches, 0 path mismatches, 0 tag errors, 0 tags with a wrong count.
- The R=4 outputs (133 MB) are dropped by the card's gate, so R=4 throughput is reported but its output is not verified.

## 6. Results

Host: 40 batches per run, 3 runs, input and output buffers ping-pong between HBM banks. "Kernel only" queues batches with no host copies; "overlapped" copies the next input and previous output every batch.

| Batch | Kernel only (GCUPS) | Overlapped end to end (GCUPS) | Verified |
|---|---|---|---|
| R=1 (260,000 pairs) | 2,306.65 - 2,307.00 | 2,208.63 / 2,208.97 / 2,210.55 | yes |
| R=4 (1,040,000 pairs) | 2,329.21 - 2,330.00 | 2,241.63 / 2,242.44 / 2,242.49 | no (output dropped by gate) |

Overlapped is 4.2% (R=1) and 3.7% (R=4) below kernel only. Peak for this configuration is 134 x 50 x 350 MHz = 2.345 TCUPS (derived); kernel-only reaches 98.4% of it.

### Progression (measured)

| Build | Arrays | Clock | Kernel only | Overlapped |
|---|---|---|---|---|
| nw134 (first P = 50 build) | 134 | 291 MHz | 970 | 948.8 |
| nw128 | 128 | 303 MHz | 916 | 897.2 |
| **nw14a (final)** | **134** | **350 MHz** | **2,307** | **2,208.6** |

Between the first P = 50 build and the final one the throughput rose 2.33x: the result collector was pipelined (one result every 4 cycles instead of one per 12-13 cycles, which had capped any array count at about 1 TCUPS), walker and PE timing paths were shortened so the clock closes at 350 MHz instead of 291 MHz, and the memory movers use 64-beat bursts with 32 outstanding requests.

### Smith-Waterman for comparison (same framework, same card)

| Design | Arrays x PEs | Clock | Kernel only | Overlapped |
|---|---|---|---|---|
| Smith-Waterman-Gotoh (build B) | 140 x 25 | 333 MHz | 1,045 | 1,018.7 |
| Needleman-Wunsch (final) | 134 x 50 | 350 MHz | 2,307 | 2,208.6 |

The NW PE is about half the area of the SW PE, so the same chip holds about twice as many PEs.

## 7. Where the numbers are bounded

- Compute: PEs x clock (2.345 TCUPS peak here). The chip is 97% full in CLBs, so more arrays do not fit.
- Input and output bandwidth: at 2.2 TCUPS the design moves 8.8 GB/s in and 7.1 GB/s out (derived from bytes per cell and the measured throughput), sustained in the overlapped runs. A separate host-only test with both directions at once measured 14.0 GB/s combined (7.8 in / 6.25 out when each direction is divided by the whole test time, which understates the faster direction).
- Host DMA contention accounts for the 4% gap between kernel-only and overlapped (not separately measured).

## 8. Reproduction

Sources: `nw_uram/rtl/` (RTL), `nw_uram/host/` (packing, host tool, XRT host), `nw_uram/test/` (reference and vector generator), `nw_uram/link/` (build scripts, 350 MHz clock and placement scripts). Card run script and logs: `nw_uram/results/card_2026-11-28_nw14/`. xclbin md5 27a3df582a7e47096877bf6c1ae4ebb0.

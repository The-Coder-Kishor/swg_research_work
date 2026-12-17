# Slide 1: Exact Needleman-Wunsch alignment on the Alveo U50

Sai Aditya and Neha Murthy

- Needleman-Wunsch aligns two DNA sequences end to end and scores the match
- It fills a grid: each cell comes from its three neighbours
- Affine gaps: opening a gap costs 3, extending it costs 1
- Traceback walks the grid back and returns the alignment itself
- Goal: exact, with full path, above 500 GCUPS (billion cells per second)

# Slide 2: Why it is interesting, and the risks

- Cells on one anti-diagonal are independent, so a systolic array of PEs fits
- Thousands of PEs fit on one card, all computing every cycle
- The hard part: traceback needs a direction per cell, O(m x n) storage
- Short pairs must also be fed fast enough
- Risks: block RAM per PE, input bandwidth, workload definition, measuring on the card

# Slide 3: Reference papers: what already exists

- Closest to us: DP-HLS, the same problem built with HLS
- Speed to compare against: two Smith-Waterman designs
- Not directly comparable: computed peaks, or a different algorithm

| Paper | Work | Result | Idea for us |
|---|---|---|---|
| DP-HLS (Cao et al.) | Global affine, traceback; 2,048 PEs, 250 MHz, VU9P | 2.85 M alignments/s, about 187 GCUPS at 256 x 256 (reported, co-simulation estimate) | Our direct comparison |
| FPGASW (Fei et al. 2018) | Smith-Waterman, affine, traceback | 105.9 GCUPS off-chip, 76.8 on-chip (reported) | Keep traceback on chip; direction bandwidth bound |
| Ben Abdelhamid, Yamaguchi 2020 | Smith-Waterman on HBM2 | 429.39 GCUPS (reported) | Systolic array fed from HBM2 |
| Sarkar et al. 2020, 2024 | Linear gaps, parallel traceback | 128 GCUPS (reported, computed peak) | Parallel traceback |
| WFA on FPGA 2022 | Different algorithm, no hardware traceback | 2,876 GCUPS (reported, whole matrix counted) | None: not comparable |

# Slide 4: The gap and our aim

- Most FPGA aligners are local, report computed peaks, or lack hardware traceback
- DP-HLS does global affine with traceback, from an HLS template and an estimate
- We built by hand for speed: a 62-LUT PE, 8x smaller than HLS
- Thousands of PEs, exact NW-affine, full on-chip traceback, routed on a real HBM-card shell
- Aim: beat the published results with a measured end-to-end number

# Slide 5: What we built (all measured)

- Hand-written Verilog PE: 62 LUT, 25 FF, 4-bit difference-encoded values
- 25-PE array: stripe FIFO, double-banked traceback RAM, traceback state machine; pairs up to 200 x 256
- 80 arrays, 2,000 PEs, credit-based dispatcher and result tree
- HLS movers through HBM, packaged kernel, v++ link, XRT host with C checker
- Routed on the U50 shell at 300 MHz, timing met, 1 h 54 min build

# Slide 6: Results and optimisations

| Item | Value | Basis |
|---|---|---|
| Routed clock with shell | 300 MHz, worst slack +0.023 ns | measured |
| Correctness | 240/240 pairs, 208/208 edge cases, emulation 8/8 | measured |
| Peak | 2,000 PEs x 300 MHz = 600 GCUPS | model |
| Sustained | 522 GCUPS at 87% PE utilisation | model |
| Input cap at 100 x 100 pairs | about 429 GCUPS | model |

- Hand RTL PE: 62 LUT versus about 500 LUT in HLS
- Difference encoding keeps every value in 4 bits
- Traceback of one pair overlaps scoring of the next
- Replicated, registered enables fixed the clock
- Shell leaves 2,232 RAMB18, so 87 arrays at most

*Measured = Vivado routed or simulation; model = arithmetic from measured inputs; reported = from the cited paper.*

# Slide 7: Further ideas

- Short pairs: send the input in a more compact form, so the array never waits
- Faster clock: 333 million steps per second instead of 300 (passed in Vivado, measured)
- More PEs: 88 arrays instead of 80 (estimate)
- Longer pairs: keep traceback in spare memory, up to 512 characters
- Extras: a local-alignment (Smith-Waterman) mode, and power per GCUPS

# Slide 8: Objective and ask

- Objective: measured end-to-end GCUPS for exact NW with traceback, above the published results
- Pair lengths such as 100, 150, 175, 200
- Ask 1: access to run on the card, a host or a way to submit our xclbin and host
- Ask 2: your view on target pair lengths and alphabet

# Speaker notes (6:00 total)

## Slide 1: Introduction (1:00)

Good afternoon, sir. We are Sai Aditya and Neha Murthy, and our project is Needleman-Wunsch alignment on the Alveo U50. As we know, Needleman-Wunsch takes two DNA sequences and finds the best end-to-end alignment between them.We use affine gaps, so opening a gap costs 3 and extending it costs 1. Once the grid is full, traceback walks from the last cell back to the first and gives the alignment itself, not only the score. Our goal is to do this exactly, with the full path, at over our reference. 

## Slide 2: Why it is interesting, and the risks (0:40)

Why is this interesting? Cells on the same anti-diagonal do not depend on each other, so a systolic array of processing elements can work on a whole diagonal at once, and thousands of PEs fit on one card. The compute is regular. The hard part is traceback: it needs the direction of every cell, so storage grows with m times n. Short pairs also need input fast enough to feed the array. Our risks are block RAM per PE, input bandwidth, the workload definition, meaning lengths and alphabet, and measuring on the card.

## Slide 3: Reference papers (0:50)

The related work falls into three groups. The closest is DP-HLS from UCSD. Its kernel two is global affine with traceback, the same problem as ours, built from an HLS template. It uses 2,048 PEs at 250 MHz on a VU9P and reports 2.85 million alignments per second, which works out to about 187 GCUPS. That figure comes from co-simulation cycle counts. Second, the speed we compare against: FPGASW reports 105.9 GCUPS and an HBM2 design reports 429, both for Smith-Waterman. From FPGASW we take the choice to keep traceback on chip, and from the HBM2 paper the idea of feeding a systolic array from HBM. Third, papers we cannot compare directly: Sarkar's 128 GCUPS is a computed peak, and the wavefront paper is a different algorithm with no hardware traceback.

## Slide 4: The gap and our aim (0:35)

So here is the gap. Published FPGA aligners are local, or report computed peaks, or have no hardware traceback. DP-HLS is the closest. It is exact global affine with traceback, but it comes from an HLS template and an estimate on an F1 board. We built our Processing elements by hand for one reason: speed. Our PE is 62 LUTs against about 500 from HLS, so far more PEs fit and the clock is faster. Our aim is to beat the published results on this problem: exact NW affine with full on-chip traceback, thousands of PEs on an HBM card, routed on the real shell, with a measured end-to-end number. Everything except that last number is built.

## Slide 5: What we built (0:55)

The processing element is hand-written Verilog. It uses difference encoding, so every value fits in four bits, and it takes 62 LUTs. The HLS version of the same PE took about 500. It handles pairs up to 200 by 256 on chip. We put 80 of these arrays, 2,000 PEs, behind a credit-based dispatcher and a result tree. HLS mover kernels stream pairs and results through HBM, and we have the packaged kernel, the link, and an XRT host with an independent C checker. We have managed to build on the cluster and this design is routed on the at 300 MHz with timing met.

## Slide 6: Results and optimisations (0:55)

The output is bit-exact against a C reference, including every path operation: 240 of 240 pairs through the full 80-array top, a 208-pair edge-case set built from known failure cases, and 8 of 8 in hardware emulation. Peak is 2,000 PEs times 300 MHz, which is 600 GCUPS. Sustained is 522, a model, from 87 percent PE utilisation measured in simulation. The optimisations are hand RTL over HLS, difference encoding, traceback overlapping the next pair's scoring, and replicated registered enables, which fixed the clock because shared nets were the limit, not arithmetic. We also found two limits. The shell leaves 2,232 block RAMs, so 87 arrays at most. And one input beat per cycle caps 100 by 100 pairs near 429 GCUPS, a model figure. Packing query characters fixes it.

## Slide 7: Further ideas (0:35)

Here is what we plan next. For short pairs, we would send the input in a more compact form so the array never waits. 

We would raise the clock from 300 to 333 MegaHz.

Using Leaner data movers we intend to increase to 88 arrays instead of 80. 

For pairs up to 512 characters, we would keep traceback in a spare kind of memory the design does not use today.

## Slide 8: Objective and ask (0:30)

By the end we want a measured, end-to-end GCUPS number for exact NW with traceback at several pair lengths, for example 100, 150, 175 and 200, that sits above the published FPGA results. 

## If asked

- Why NW and not Smith-Waterman: we target exact end-to-end alignment; a Smith-Waterman mode switch on the same array is an idea on slide 7.
- Why is 522 a model: the card run is not available yet; the 300 MHz routed clock and 87 percent utilisation are measured, the product is arithmetic.
- Which lengths are best: multiples of 25 (150 or 200), where the model gives about 570 to 590 GCUPS.
- Why no card number: the card host node08 refuses our account, hence the ask.

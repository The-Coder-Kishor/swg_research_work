# NW (Needleman-Wunsch) on the U50: one plausible direction for the main project

Status: idea only, nothing built. Written 2026-10-09 from a chat discussion. Every number below is an estimate from op counts and the datasheet, not a measurement, unless marked "measured" (those come from the GEMM work in `miniproject1/`).

## The idea

Build a systolic-array Needleman-Wunsch (global alignment) accelerator on the U50 and aim above 500 GCUPS (giga cell updates per second) on pairs of short and medium length. The relayed offer from the professor: above 500 GCUPS on sequences that fit on the card is worth an A. Long sequences are out of scope ("fits on the card" only), which is also what makes on-chip traceback possible.

## Why it looks easier than the GEMM designs

- **Tiny PE, no DSPs.** A cell update is `H = max(Hdiag + s, E, F)` with `E = max(E - ext, Hleft - open)`, `F` likewise: a few small integer adds and max operations. Rough cost: about 100 LUT per PE (linear gap, 16-bit), about 250 LUT (affine). Our fp32 MAC is 5 DSP and about 625 LUT (measured). The device has 872K LUT and 5,952 DSP.
- **Resource arithmetic.** 500 GCUPS at 280 MHz needs about 1,800 PEs; use 2,000-2,500 for margin. That is roughly 180K-450K LUT depending on the gap model, so it fits, with the routing caveat below.
- **Nearest-neighbour wiring.** A linear chain has no shared enable/valid net. The GEMM clock was limited to about 280 MHz (measured) by one valid-bit net with about 1,100 loads per process. The fix that worked there (split into processes joined by streams) maps directly onto chains of 64-128 PEs.
- **No bandwidth wall.** 150-character pairs are about 75 cells per input byte, so 500 GCUPS needs about 7 GB/s of input. One HBM pseudo-channel gave 12.5 GB/s in our probes (measured).
- **Easy to check.** A CPU reference is about 20 lines, and cosim can compare every cell.

## Reference point from the lecture (reported, 2026-10-10)

FPGASW (Fei et al. 2018, slides L11 pages 61-86): 512 PEs, 200 MHz, 105.9 GCUPS on a Virtex-7 XC7VX485T, 76% of slices (57,870), 87% of BRAM (896), 44 W, with traceback. 500 GCUPS is 4.7x that. Their implied cost is at most about 450 LUT sites per PE including everything else on the chip, against the 100-250 LUT assumed above, so the PE cost estimate is the first thing to check with a csynth run. See HANDOFF.md for the system model built on this.

## Roofline for it

Peak = PEs x clock. 2,048 PEs at 280 MHz = 573 GCUPS. To clear 500 you need about 87% utilisation, or more PEs. Utilisation is decided by how pair lengths line up with array length (below), not by memory.

## Traceback (the dangerous part)

- Each cell stores its direction: 2 bits (linear gap) or about 4 bits (affine). At 500 GCUPS that is 125 GB/s or 250 GB/s of writes, against a datasheet HBM total of 316 GB/s (a measured peak; the nominal figure is 201 GB/s and the card is power-limited, so 125 GB/s is 40% of the peak but 62% of nominal) (the GEMM WRITEUP now says 316 as well; the old "about 460 GB/s" was the theoretical 32 x 14.4 sum). Not viable through HBM.
- **Keep it on chip.** On-chip memory is about 28.5 MiB (1,344 BRAM36 + 640 URAM). A 150x150 pair is about 5.6 KB (linear) to 11 KB (affine). Each PE writes its bits into a local RAM, with about 18 PEs sharing a 36-bit BRAM word. A traceback walk is m+n steps, about the same cycles as computing the pair on a matching array, so one small state machine per array keeps pace. Only the alignment path (a few hundred bits) leaves the chip.
- **Where it stops fitting.** Storage is (arrays in flight) x 2 (double buffer) x bits x m x n. With 32 arrays doing 1000x1000 pairs that is 128 Mbit (linear) or 256 Mbit (affine), which is too much; fewer, longer arrays (for example 4 arrays of 512 PEs) cut it by 8x. This is why "medium" is probably a few hundred to about 1-2K characters, depending on gap model and array layout.
- **Beyond that:** Hirschberg or checkpointed recompute (about 2x compute, so effective GCUPS roughly halves unless PEs double), or a banded matrix.
- The GCUPS claim must state: score-only or with traceback, gap model, sequence lengths, and whether recompute cells are counted.

## Utilisation and array sizing

- An array of P PEs handles a pair of m rows in `ceil(m/P)` stripes. A stripe takes n cycles (n = reference length), and the next stripe can start `max(n, P)` cycles after the previous one (the boundary row must clear the last PE).
- Cycles per pair = `(stripes - 1) * max(n, P) + n`. Utilisation = `m*n / (P * cycles)`.
- It is 100% when P divides m and n >= P. Example: 150x150 on P=150 is 100%, on P=128 about 59%, on P=50 100%. So the array length should be chosen per length class; lots of small arrays is better than one big one for short reads.
- A cycle-accurate model of this is the first thing to build (it would also give the bits-per-value range and BRAM budget); not done yet.

## Risks, stated once

1. **Measurement route.** The grader portal only runs GEMM. A GCUPS number on the card needs a host we control (the older host-bundle flow). Pin down with the professor: score-only or traceback, linear or affine gaps, which lengths, how it is measured on the card. The gap model changes PE cost by 2.5x, so it is a design input.
2. **Timing across two SLRs.** 2,000+ PEs will span SLR0 and SLR1. A chain is the easiest structure to pipeline across the boundary, but `SSI_BalanceSLRs` is untested on hardware (b4a, in the queue, tests it for the GEMM).
3. **PE critical path.** `H(i,j)` depends on `E(i,j)`, which depends on `H(i,j-1)` from the previous cycle: add, max, max in one cycle at about 280 MHz. If it fails, the standard fix is interleaving two independent pairs per PE (2-cycle latency, double registers, same PE count), or difference encoding.
4. **Build time.** A hardware build is 4-6 h. A first bitstream is days, not hours, and the final clock is unknown until a build finishes.
5. **Margin.** 2,000 PEs at 280 MHz and 85% utilisation is about 476; 2,500 PEs is the safer target.

## Plan sketch (only if we pick it)

1. Pin the spec with the professor (risk 1).
2. CPU golden (score + traceback) with a scalar baseline; label it naive, and later compare against a SIMD library (for example parasail or ksw2) for any fair CPU claim.
3. Cycle model of one 128-PE chain plus traceback unit; bits per value; LUT and BRAM per PE; array layout per length class.
4. HLS for one chain: csim, csynth gate (II=1, LUT and BRAM per SLR), cosim.
5. Scale PE count, build for hardware, measure.

## Open questions

- Exact metric and scoring scheme the professor means.
- Whether a host we control can be run on the card.
- Linear or affine gaps; typical pair lengths ("medium" = what).

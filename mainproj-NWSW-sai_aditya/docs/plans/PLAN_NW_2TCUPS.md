# NW (affine, full traceback) toward 2 TCUPS on one U50: plan

Written 2026-11-27. Marked: **measured** (card run, routed checkpoint or synthesis run), **derived** (arithmetic on measured numbers), **estimate** (judgement, not measured).

## 1. Where NW stands (measured, 2026-10-25)

- Best build: 86 arrays x 25 PEs = 2,150 PEs at 300 MHz (`~/keep/nw_a86_f300.xclbin`).
- 200 x 200 pairs: 609.0 GCUPS kernel-only, 524.2 overlapped end to end, checkbin PASS.
- Limit: block RAM. The old NW array keeps a private RAMB18 per PE for traceback; 88 arrays failed in the placer (block RAM sites exhausted). LUTs and slices were not the limit.
- Same algorithm family as SW: Gotoh affine, match 2, mismatch -1, open 3, extend 1, 4-bit traceback per cell (`nw_core.h`).
- The NW design never got the SW work of November: URAM traceback memory, HBM bank split, the ov5 host, the extract_reset fix, the pblocks.

## 2. The NW PE is half the size of the SW PE (measured 2026-11-27)

25-PE chain, same flow, 3.0 ns, out of context:

| | LUT | FF | Slices | Slack at 3.0 ns |
|---|---|---|---|---|
| NW v4 chain | 1,089 | 710 | 214 | +0.886 |
| SW chain (B) | 1,850 | 1,962 | 464 | +0.538 |

NW per PE: 43.6 LUT, 28.4 FF, 8.6 slices. NW needs no running score, no best score, no best address and no zero flag.

## 3. Budget numbers taken from SW build B (measured from its routed checkpoint)

- Slices available to arrays at B's fill: about 81,600 (whole chip 104,421 used of 108,840; shell about 21,600).
- Per-array overhead (input buffers, traceback walker, result packing, control): about 172 slices per array (derived).
- End-to-end efficiency: 87.4% of PEs x clock (1,018.7 measured vs 3,500 x 333 MHz).
- Input stream: 128 bits per kernel cycle (`sw_axis.v`, `s_axis_tdata[127:0]`); a 200 x 195 pair takes 9.0 beats (2,336,024 beats for 260,000 pairs, measured), so the core can be fed at most about 4,450 cells per cycle = **1.48 TCUPS at 333 MHz** (derived). This is a hard ceiling for anything built on this input path.
- Host and PCIe at 1,018.7 GCUPS: about 3.7 GB/s each way (derived from 37.4 MB in, 33.3 MB out per 10.2 ms batch). 2 TCUPS needs about 7.3 GB/s each way.

## 4. Plan

### Step 1: put the NW PE into the SW infrastructure
Use `sw_uram/rtl_v12` (URAM traceback memory, bank split, ov5 host, extract_reset, pblocks) with the NW PE and the NW walker (start at the corner cell (m, n), no best-score search). This removes the block RAM limit.
- Array: NW chain about 214 slices + overhead about 150 (the SW best-score selection in `sw_array.v` lines 92-97 goes away; estimate) = about 365 slices.
- About 220 arrays = 5,500 PEs fit in 81,600 slices (derived).
- At 333 MHz and 87.4%: about 1.60 TCUPS on area, but capped by the input path at **about 1.45 TCUPS** (derived).
- Memory: SW uses 2 URAM per 25-PE array; 220 arrays = 440 URAM of about 636 available, the rest go to BRAM arrays as in B (derived).

### Step 2: widen the input path to 256 bits per cycle
Two 128-bit beats per cycle into the core (mm2s reads 256 bits per cycle from HBM; one pseudo channel gives well above the about 7 GB/s needed). The ingest ceiling moves to about 2.97 TCUPS (derived), so area becomes the limit again. Cost: mm2s width, the input distributor in `sw_top.v`, host packing unchanged except beat grouping (estimate: a few hundred slices once, not per array).

### Step 3: 50-PE chains
Overhead is paid per array; at P = 50 it costs about 3 slices per PE instead of 6-7. Per PE all-in: 8.6 + 3.0 = about 11.6 slices, so about 7,000 PEs fit (derived). m = 200 splits into 4 whole stripes, so no extra padding at 200 x 200; mixed lengths lose more to the last stripe (simulate). Longer chains add no logic depth (neighbour-to-neighbour only).
- 7,000 PEs x 333 MHz x 87.4% = **about 2.04 TCUPS** (derived).
- Memory: about 560 URAM at SW's rate (2 per 25 PEs); with BRAM arrays for the rest this fits (estimate, check).

### Step 4: clock and efficiency
- The NW chain has 0.89 ns of slack at 3.0 ns out of context (about 475 MHz alone); on a full chip 333-360 MHz is the realistic range (estimate).
- Pair scheduling on the host (length-sorted batches) to lift 87.4% toward about 92% (estimate).

### Scenarios

| After step | PEs | Clock | Efficiency | Ceiling from input | GCUPS (derived) |
|---|---|---|---|---|---|
| Today (measured) | 2,150 | 300 | | | 524 overlapped |
| 1 | about 5,500 | 333 | 87% | 1.48 TCUPS | about 1,450 |
| 1 + 2 | about 5,500 | 333 | 87% | 2.97 TCUPS | about 1,600 |
| 1 + 2 + 3 | about 7,000 | 333 | 87% | 2.97 TCUPS | about 2,040 |
| + 4 | about 7,000 | 350 | 92% | 3.12 TCUPS | about 2,250 |

### Risks
- Slices per PE in place on a 96%-full chip may be worse than the out-of-context 8.6 (SW: in place 410 per chain vs 464 out of context, so so far it has been better, not worse).
- PCIe at about 7.3 GB/s each way, both directions at once: not yet measured on this card. The diag host can measure it on the current xclbin before any build.
- 7,000 PEs: placement and routing time, and the 333 MHz clock, on a chip this full are unproven.
- Traceback memory at 7,000 PEs: URAM plus BRAM split has to be worked out (as for B).

## 5. Order of work, each checked before the next
1. Chain-level synthesis (no builds): NW chain at P = 50; NW array in the SW framework at P = 25 and 50; record slices and slack.
2. PCIe bandwidth test with the diag host on the current xclbin (both directions at once, 7+ GB/s).
3. RTL: NW PE + NW walker in `rtl_v12`, then the 256-bit input path; all simulation cases PASS against `nw_core.h`.
4. One full build at the array count the chain numbers predict; card run; checkbin.

## 6. Step 1 results so far (measured 2026-11-27, chain_cmp flow, 3.0 ns, out of context, no pblock)

| Chain | PEs | LUT | FF | Slices | Slices per PE | Slack at 3.0 ns |
|---|---|---|---|---|---|---|
| NW v4 | 25 | 1,089 | 710 | 214 | 8.6 | +0.886 |
| NW v4 | 50 | 2,173 | 1,410 | 411 | 8.2 | +0.737 |
| SW (rtl13) | 25 | 1,850 | 1,962 | 464 | 18.6 | +0.538 |
| SW (rtl13) | 50 | 3,712 | 3,912 | 928 | 18.6 | +0.510 |

- A 50-PE chain costs no more slices per PE than a 25-PE chain (8.2 vs 8.6 for NW) and loses 0.15 ns of slack, still +0.74 ns at 3.0 ns. P = 50 does not hurt the chain itself; its gain is only in the per-array overhead, as planned.
- Not yet done: the NW array in the SW framework (needs RTL: NW PE and corner-start walker in place of the SW best-score search in `sw_array.v`), and the PCIe bandwidth test (needs one card job).

## 7. NW array written and measured (2026-11-27)

`nw_uram/` (see its README). Simulation, P = 25: all PASS (NA = 4, 20, 136, 140; small, edge, mix, 200; with and without output stalls) against `nw_align`.

Array synthesis + route, out of context, 3.0 ns, same flow (measured):

| Array | PEs | LUT | FF | Slices | Slices per PE | Slack at 3.0 ns |
|---|---|---|---|---|---|---|
| NW | 25 | 1,518 | 967 | 331 | 13.2 | +0.589 |
| SW (B design) | 25 | 2,831 | 2,680 | 617 | 24.7 | +0.465 |
| NW | 50 | 2,589 | 1,590 | 535 | 10.7 | +0.513 |
| SW | 50 | 5,106 | 4,808 | 1,121 | 22.4 | +0.396 |

- The NW array is 54% of the SW array at P = 25. Per-array overhead (array minus chain): NW 117 slices, SW 153; at P = 50 NW 124, SW 193. The 172 in-place SW number from build B is higher because it includes sw_unit's output side.
- P = 50 cuts slices per PE by 19% for NW (13.2 -> 10.7).
- Rest of the unit (sw_unit non-array part, in place in B: 180 LUT, 505 FF per unit, about 65 slices) is unchanged for NW.

Units per budget (derived; kernel budget 80,296 slices = B's 81,577 minus mm2s/s2mm 1,281; unit = array + 65):

| | Unit slices | Units | PEs |
|---|---|---|---|
| NW P = 25 | 396 | 202 | 5,050 |
| NW P = 50 | 600 | 133 | 6,650 |

In place SW units were 16% smaller than their out-of-context sums (B: 573 per unit vs 617 + 65), so these counts are conservative (estimate: up to about 6,000 / 7,900 PEs).

Efficiency at P = 50 (derived): one array does S x G + drain cycles per pair. m = 200, n = 195: P = 25: 8 x 195 + 33 = 1,593 cycles (98% of PE-cycles useful); P = 50: 4 x 195 + 58 = 838 cycles (93%). The drain (P + 8 cycles with the array idle) costs 5 points more at P = 50. Overlapping the drain with the next pair's first stripe would recover about 5 points (RTL change in `nw_array.v` state machine; not done).

Projection with measured SW efficiency (87.4% overall = 98% array x 89% other), 333 MHz (derived, not measured):

| Case | PEs | Efficiency | TCUPS |
|---|---|---|---|
| P = 25, 256-bit input | 5,050 | 87% | 1.46 (capped at 1.48 by 128-bit input) |
| P = 50, drain not overlapped | 6,650 | 83% | 1.84 |
| P = 50, drain overlapped | 6,650 | 88% | 1.95 |
| P = 50, drain overlapped, in-place packing as in B | 7,900 | 88% | 2.3 |

Needed for P = 50: (1) 256-bit input (at P = 50 the 60 free header bits cannot hold a 100-bit stripe, so a 200 x 195 pair stays 9 x 128-bit beats and caps at 1.48 TCUPS; with 256-bit beats it is 5 beats: header + stripe 0, stripes 1-2, stripe 3, 2 reference beats, a cap of about 2.6 TCUPS at 333 MHz); (2) a one-stripe-per-beat input format (two stripes of 100 bits do not fit a 128-bit beat) in `sw_top.v` and `sw_hbuild` (`sw_host.h`); (3) the drain overlap.

## 8. Overnight progress, 2026-11-27 night (all in `nw_uram/`)

Done (simulation PASS unless marked):
- Fast traceback walker (one step per 2 cycles; the old one took 4). At P = 50 on the 200 x 195 set the walker is busy 46% of the time, so it is not a bottleneck (measured in simulation).
- Drain overlap: the next pair starts while the previous drains. P = 50 on the 200 x 195 set: array busy 97% of PE-cycles (194 of 200), was 90.5% (measured in simulation, 4 arrays, 120 pairs).
- 256-bit input path (parameter WB, native format: header + stripe 0, two stripes per beat, 128 reference bases per beat): a 200 x 195 pair is 5 beats instead of 9. Mover with a 256-bit stream built (`~/uram/nw13/mover`, C-level test PASS).
- P = 50 arrays, MAXS = 4, in simulation: 10 vector sets (random, edge, unrelated, gap-heavy, tiny-n, short back-to-back), with and without output stalls, 4 and 20 arrays, mixed URAM/BRAM: all PASS. P = 25 / 128-bit regression PASS.
- Host: `host/nw_host.h`, `host/nw_host_tool.c` (genbin, checkbin, checkbinx against `nw_align`), `host/nw_xrt_host_ov5.cpp` (same as the SW ov5 host). Host packing equals the testbench packing bit for bit at P = 50 / 256-bit (120-pair and 60-pair sets). Card inputs generated on the cluster (`~/uram/nw13/host/in_nw_x4.bin`, 260,000 pairs, 1,300,000 beats of 256 bits; meta `1300000 520000 260000 10399998400`).

Area and timing, one full unit (`sw_unit` with the NW array), out of context, same flow (measured):

| Unit | PEs | LUT | FF | Slices | Slack |
|---|---|---|---|---|---|
| P = 25, 128-bit | 25 | 2,006 | 1,705 | 439 | +0.276 at 3.0 ns |
| P = 50, 256-bit | 50 | 3,352 | 2,676 | 725 | +0.367 at 3.0 ns |
| P = 50, 256-bit | 50 | 3,354 | 2,676 | 718 | +0.262 at 2.857 ns (350 MHz) |
| P = 50 array only | 50 | 3,063 | 1,921 | 624 | +0.259 at 2.857 ns |

Per PE: 14.4 slices at P = 50 (unit), versus 24.7 for the SW array at P = 25 (array only; SW unit in place was 573 / 25 = 22.9). The fast walker and the overlap cost about 89 slices per array at P = 50 over the first NW array (535 -> 624).

Array count (derived): kernel budget about 80,300 slices; in-place units were 16% smaller than out-of-context in SW build B, so about 610 slices per unit in place gives about 131 units (6,550 PEs); two builds, NA = 134 and NA = 124. Projection at 350 MHz with efficiency 0.97 (array, simulated) x 0.89 (rest, from SW) = 0.86: NA = 134 gives 6,700 x 350e6 x 0.86 = 2.0 TCUPS; NA = 124 gives 1.87 (derived). If the clock closes at 333: 1.9 / 1.78.

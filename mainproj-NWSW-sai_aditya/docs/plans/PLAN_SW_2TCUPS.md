# SWG toward 2 TCUPS on one U50: measurements and plan

Written 2026-11-27, after build B (140 arrays, 333 MHz, 1,018.7 GCUPS overlapped end to end, checkbinx PASS).
Marked: **measured** (from a routed checkpoint, a synthesis run or a card run), **derived** (arithmetic on measured numbers), **estimate** (judgement, not measured).

## 1. Algorithm (confirmed from the C reference)

`sw_uram/sw_core.h`, `sw_align()`, used by `sw_uram/test/gen_sw_vec.c` (same file in `sw/test/`), which writes the `v_*.txt` vector files that checkbinx compares against:

- Smith-Waterman-Gotoh, three recurrences: E (gap along the reference, kept as a running value per row), F (gap along the query, one value per column, `fprev`/`fcur`), H = max(H_diag + s, E, F, 0).
- Scoring `nw_params p = {2, 1, 3, 1}`: match +2, mismatch -1, gap open 3, gap extend 1 (`e_open = H_left - 3`, `e_ext = E - 1`, same for F).
- Traceback word 4 bits per cell: 2-bit direction (diag / E / F / zero), E-extend bit, F-extend bit. Traceback starts at the best cell (tie-break on the hardware's cell order) and stops at a zero cell.
- The hardware PE (`rtl_v12/sw_pe.v`) computes the same recurrence in difference form (4-bit vertical and 2-bit horizontal differences); the absolute score is rebuilt off the loop in 9 bits.

## 2. Where the area goes today (B, measured from `diag/routed.dcp`)

| Block | Slices | LUTs | FFs |
|---|---|---|---|
| Whole chip used | 104,421 of 108,840 (95.9%) | 567,919 (65%) | 662,602 (38%) |
| Shell (static region + ULP glue, not ours) | about 21,600 (derived) | 111,324 static | 136,906 static |
| Our kernel, 140 arrays | 81,577 | 437,965 | 491,154 |
| One array, all of it | about 582 (derived, kernel / 140) | 3,078 | 3,185 |
| of which the 25-PE chain | about 410 (derived, 70% by LUT share) | 2,166 | 2,160 |
| of which per-array overhead (input buffers, traceback walker, result packer, control) | **about 172 (derived)** | 912 (incl. 222 LUTRAM, 93 SRL) | 1,025 |
| mm2s + s2mm | 1,281 | 4,209 | 6,790 |

Per PE in place: 86.6 LUT, 86.4 FF (measured). The chip is slice-limited (96%) while LUTs are at 65% and FFs at 38%: packing, not logic, is the wall.

NW vs SW chain, same flow, 25 PEs, 3.0 ns, out of context (measured):

| | LUT | FF | Slices | Slack at 3.0 ns |
|---|---|---|---|---|
| NW v4 | 1,089 | 710 | 214 | +0.886 |
| SW (rtl13) | 1,850 | 1,962 | 464 | +0.538 |

The SW PE has about 58 more flip-flops than the NW PE. From `sw_pe.v` lines 105-143 they are: `hacc` (9), `h_max` (9), `a_max` (9), `a1`/`a2` (18, two-cycle delay of the traceback address), `fs_r`, `enc`, `z_o`, `fs_q`, `vl2`, `en1`, `en2` (7). 45 of the 58 serve the best-score search.

## 3. Budget for 2 TCUPS

At B's overlapped efficiency (87.4% of PEs x clock, measured), 2 TCUPS needs PEs x clock = 2.29e12 (derived):

| Clock | PEs needed | Slices per PE, all-in, within 81,600 slices |
|---|---|---|
| 333 MHz | 6,870 | 11.9 |
| 360 MHz | 6,360 | 12.8 |
| 400 MHz | 5,720 | 14.3 |

Today: 23.3 slices per PE all-in (derived). So 2 TCUPS needs the all-in PE cost cut by about 40-50%, plus some clock.

## 4. The three levers, judged

### Lever 1: smaller PE. Usable, the biggest lever.
1a. **Drop the per-PE address delay and best address (27 FF).** Write a fifth traceback bit, "this cell raised the row maximum", into the traceback memory instead of keeping `a1`, `a2`, `a_max`. The walker finds the start cell as the last flagged cell of the winning row. Costs: traceback word 4 to 5 bits (URAM is at 42%, room exists); the walker scans up to n entries of one row per pair (needs a cycle check that the walker stays hidden behind compute). Same tie-break as `sw_core.h` because the flag is set only on a strict increase. Estimate: PE FFs 86 to about 59, LUTs down about 10 (the 9-bit address mux), chain slices about -20%.
1b. **Move the absolute-score path (`hacc` + `h_max` + 9-bit compare, 18 FF) into DSPs.** 5,948 DSP48E2 are unused. A DSP in accumulate mode holds `hacc` (P = P + v, reset at stripe start through OPMODE); the compare with `h_max` stays in fabric, or uses a second DSP for pairs of PEs. Estimate: another -15 to -20% chain slices if it works; risk: DSP columns fix where PEs sit, and DSP-to-fabric routing may cost clock. Needs a chain experiment first.
1c. Not usable: narrower score words (differences are already 4 and 2 bits, the score is already 9 bits); any logic-depth change (ruled out).

### Lever 2: lower per-array overhead. Usable, medium.
2a. **Longer chains, P = 50.** The 172-slice overhead is paid per array; at P = 50 it is spread over twice the PEs: 6.9 to about 3.4 slices per PE (derived). For m about 200 (the test sets), 200 / 50 = 4 full stripes, no extra padding; for mixed lengths the last stripe wastes up to 49 rows instead of 24 (efficiency loss depends on the length mix, measure in simulation).
2b. **Move input buffers out of LUTRAM.** `refw`, `qe`, `qo`, `fifo` in `sw_array.v` are 222 LUTRAM + 93 SRL per array; BRAM is at 21.5% (about 1,000 BRAM36 free). Estimate: overhead 172 to about 130 slices.

### Lever 3: higher clock. Usable but small and uncertain.
The chain alone has 0.54 ns slack at 3.0 ns (about 400 MHz on its own, measured out of context). The full chip closes at 333 MHz at 96% slices; the limit is wire length on a full chip. A smaller PE also lowers congestion. Estimate: 333-360 MHz after levers 1-2; 400 MHz is not realistic on this card at this fill.

### Lever 4 (extra): efficiency 87.4% to about 92%.
Losses are array fill and drain between pairs, stripe padding, and the 2.4% host gap. Pair scheduling that keeps arrays full (sort or bin pairs by length per batch) is host-side and cheap. Estimate +3 to +5%.

## 5. Scenarios (all derived from the estimates above)

| Step | Slices per PE all-in | PEs in 81,600 | Clock | Efficiency | GCUPS |
|---|---|---|---|---|---|
| Today (measured) | 23.3 | 3,500 | 333 | 87.4% | 1,019 (measured) |
| + 1a (flag bit) | about 19.0 | about 4,300 | 333 | 87% | about 1,250 |
| + 2a, 2b (P = 50, BRAM buffers) | about 15.8 | about 5,150 | 333 | 87% | about 1,490 |
| + lever 4 (scheduling) | about 15.8 | about 5,150 | 333 | 92% | about 1,580 |
| + clock to 360 | about 15.8 | about 5,150 | 360 | 92% | about 1,710 |
| + 1b (DSP score path), if it works | about 13.3 | about 6,100 | 350-360 | 92% | about 1,950-2,020 |

**Correction (added the same day): input ceiling.** The core takes one 128-bit beat per cycle (`sw_axis.v`), and a 200 x 195 pair is 9.0 beats (measured: 2,336,024 beats for 260,000 pairs). That caps the core at about 4,450 cells per cycle = 1.48 TCUPS at 333 MHz (derived). Every row above 1,480 needs the input path widened to 256 bits per cycle first (ceiling about 2.97 TCUPS); see `PLAN_NW_2TCUPS.md` step 2, the same change applies here.

## 6. Order of work (each step checked before the next)

1. Chain-level synthesis experiments only, no builds: (a) PE with flag bit, (b) PE with DSP score path, (c) P = 50 chain, (d) array with BRAM buffers. Record LUT / FF / slices / slack per variant (chain_cmp flow).
2. C model first for the flag-bit traceback start (`sw_core.h` variant), check it gives identical start cells and paths on all `v_*.txt` sets.
3. RTL for the chosen variants, all 8 simulation cases PASS, plus checkbinx in simulation.
4. One full build at the array count the chain numbers predict, card run, checkbinx.
5. Host scheduling (lever 4) can be done at any time on the current xclbin.

## 7. Assessment

- 1 TCUPS verified (today) is a solid stopping point.
- 1.5 TCUPS on this card is reachable with levers 1a + 2 (estimate); a few weeks of careful work, mostly chain experiments and one build.
- 2 TCUPS needs every lever to work, including the DSP score path (1b), which is unproven. Treat it as a stretch target.

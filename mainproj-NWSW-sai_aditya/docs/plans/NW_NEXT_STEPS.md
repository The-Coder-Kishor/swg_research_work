# NW 2 TCUPS: next steps (review of the 2026-11-27 work, written by Opus for the next session)

Target: 2 TCUPS overlapped end to end, verified, on one U50. Treat it as the goal, not a stretch. Current projection with the fixes below is 1.95-2.3 TCUPS (derived), and the clock has room (NW array slack +0.513 ns at 3.0 ns at P = 50 vs +0.465 for the SW array that closed 333 MHz in build B).

## Review of what is done
- `rtl/nw_array.v` is correct as far as review and simulation show: boundary values, tap score, DRN = P + 8, corner walker, URAM write path. Simulation coverage is good (stripe boundaries 1..200, stalls, 136/140 arrays).
- Correction made in `PLAN_NW_2TCUPS.md`: at P = 50 a 200 x 195 pair is NOT 8 beats. The header beat has only 60 free bits, so a 100-bit stripe cannot ride in it: it stays 9 x 128-bit beats (cap 1.48 TCUPS). With 256-bit beats it is 5 beats (cap about 2.6 TCUPS).
- Reports: lead with the result in one or two lines and a table; no long lists of caveats. Label numbers measured / derived / estimated, that is enough.

## Added after a second review (these matter more than anything below)
A. **Traceback walker speed: required for P = 50.** Every M/E/F step takes 4 cycles (T_ISSUE -> T_WAIT -> T_WAIT2 -> T_USE). A 200 x 195 similar pair is about 205 steps = about 820 cycles. Compute per pair is 1,593 cycles at P = 25 (walker hidden) but only 838 at P = 50, so the walker becomes the bottleneck (and gap-heavy pairs are worse). Fix: one step per cycle. The next cell is always in one of two URAM words: the current column word (an F step stays in the same column, same word, unless it crosses a stripe) or column j-1 (M and E steps). Keep the current word in a register and keep reading column j-1 ahead, so each step only selects 4 bits from words already held; stripe crossings (krow 0 -> P-1) cost the one extra read. Check walker cycles per pair in simulation at P = 50 before and after.
B. **Clock target 350 MHz** for the first NW build (kclk: period 2.857 ns). The NW array has +0.513 ns slack at 3.0 ns (P = 50), more than the SW array that closed 333. +5% if it holds.
C. **Find the kernel-level loss.** SW B kernel-only is 1,045 GCUPS = 89.7% of 3,500 PEs x 333 MHz, while one array is 98% busy on 200 x 195 pairs. The missing 8% is in the kernel (input distribution, output path, walker or unit scheduling). Run a long simulation (NA = 136, 2,000+ pairs of 200 x 195) and count idle cycles per array by cause. Whatever it is will also be in the NW kernel.
D. **Unit overhead.** Each sw_unit carries about 505 FF / 180 LUT outside the array (result op store and output). At P = 50 that is still about 10% of a unit; sharing the output store between two arrays is a candidate once (C) shows where the time goes.

## Do next, in this order (each one simulated to PASS before the next)
0. Items A and C above (A is needed before P = 50 can deliver anything).
1. **Drain overlap in `nw_array.v`** (worth about +5 points at P = 50). Let the next pair start as soon as the last stripe's input is done instead of waiting P + 8 idle cycles. Three things must travel with the old pair, not be read from live registers:
   - the traceback bank bit: capture `wb` into the write pipeline (alongside `we_sh`) so `wr_a` uses the bank of the pair that produced the data, not the current `wb`;
   - the score: two accumulators selected by a pair-parity bit that rides down the chain with `in_ls` (or a separate 1-bit shift register next to `ls_w`); a new pair with S = 1 and small `tap_k` can produce taps within a few cycles, so a single `acc` is not safe;
   - the result registers (`tm`, `tn`, `trows`, `tsb`, `tscore`) written when the old pair's last tap has arrived (a small counter per parity), and `do_start` must still wait for a free traceback bank (`tb_prod[wb] == tb_cons[wb]`).
   Add a vector set with many back-to-back short pairs (m <= P, small n) to test the overlap; keep all existing sets.
2. **256-bit input path, P = 50 format.** New packing: beat 0 = header (68 bits) + stripe 0; then two stripes per 256-bit beat; then reference at 128 bases per beat. Change `sw_axis.v` / `sw_top.v` input side, `nw_hbuild` / `nw_hrecord_beats` in the host header (keep a copy, do not break the SW host), mm2s read width. Simulate at P = 25 and P = 50.
3. **P = 50 simulation** with MAXS = 4 (m <= 200), all sets, NA = 4 and a large NA.
4. **Area at the top level**: synthesise one `sw_unit` with the NW array at P = 50 out of context to replace the "+65 slices" estimate with a measured number. Then pick the array count.
5. **PCIe test** (one card job, ask the user first): both directions at the same time, at least 7.5 GB/s each way, with the diag host on the current xclbin.
6. Only then a full build (ask the user first), using `sw_uram/link13/` (bank split, extract_reset is SW-only, post-route phys_opt, no re-route) with the NW kernel.

## Rules
- Ask the user before every card job and every full build; chain/array synthesis and simulation are fine.
- No PE logic-depth changes.
- Do not commit; the user commits.

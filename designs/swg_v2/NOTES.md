# SWG v2: SWG-short (local affine, L = 256) rebuilt on the SW-short structure

Started 2026-11-28. Goal: cut the SWG-short engine from ~60k LUT (8 engines, 523.0 GCUPS at 264 MHz) toward the
SW-short engine (~27k est.), to fit 12+ engines. Semantics unchanged: DP-HLS `local_affine` stock (`tools/swg_ref.py`):
no END pointer (a clamped cell reads DIAG), paths run to row 0 / column 0, pointer = dir (2 b) + I-extend + D-extend,
max cell = min row then min column among ties.

## Gate 0: bit-level model (`model_swg2.py`, run locally)
The cell keeps everything relative to Hd = H(i−1, j−1) (a monotone shift, so every compare and tie is unchanged):

| register | meaning | range seen (2/−3/−2/−1) | bits |
|---|---|---|---|
| hin (own) | H(i, j−1) absolute; 0 at the first column | 0..512 | 11 (≤ 5 × 256 scores) |
| V (own) | H(i, j−1) − H(i−1, j−1) | [G0, 5] = [−3, 5] | 4 signed |
| a (own) | H(i, j−1) − I(i, j−1), **saturated at −open + 1** | [0, 3] (raw up to 8) | 2 |
| U (from above) | H(i−1, j) − H(i−1, j−1) | [−3, 5] | 4 signed |
| b (from above) | H(i−1, j) − D(i−1, j), saturated | [0, 3] | 2 |

- **Open vs extend:** `open iff a > −o`, a compare against a constant on 2 bits. Saturating a/b is exact because they only feed
  this compare, plus Iext = V − a + e when it fails (a ≤ −o, so not saturated). NINF boundaries (column −1 for I, row −1 for D)
  are a = b = the saturation value.
- **Clamp:** H < 0 ⇔ hin < V − mx, with V − mx ≤ −G0 (mx ≥ Iopen = V + G0). So only hin < −G0 (≤ 3 here) can
  clamp, and the test uses the low 2–3 bits of hin. On clamp Hr = −Hd and the pointer is DIAG.
- **Outputs:** V' = Hr − U, U' = Hr − V, a' = Hr − I, b' = Hr − D (then saturated), H(i, j) = hin + U'.
- **Max cell:** SW-short's column carry plus a bottom tracker, unchanged.
- The model asserts H equals the textbook max(0, …) at every cell and compares (score, tb_i, tb_j, path) with
  swg_ref. Results are in `gate0_model.log`: scorings 2/−3/−2/−1, 2/−3/−2/−2, 1/−1/−1/−1, 2/−4/−4/−2, 3/−3/−3/−1 ×
  kinds sw / adv (tie- and clamp-heavy) / affedge × seeds 1–3 × 200 pairs.
- Pointer: all 12 (dir, iext, dext) combinations occur, so it stays 4 bits.

## What goes away vs today's SWG-short (`notes/swg_short/fill_swg_cs2_gn.cpp`), per PE
| today | v2 |
|---|---|
| tracker rings + shadows (best, col) ×2 streams ≈ 76 FF, 256:1 scanner | column carry 11 + 8 = 19 FF, no scanner |
| per-PE scoring shift chain `kp` (7 fields) ≈ 43 FF | constants broadcast per bank of 32 PEs (or fixed scoring) |
| column index chain (8 b ×2) | none (the bottom counts columns) |
| H, Hm, Hp, D0 precompute sS / sT / sp1 ≈ 51 FF | hin 11 FF |
| diff state 5–7 bit fields + mid-pipeline copies ≈ 57 FF | V 4, a 2, U 4, b 2 = 12 FF |
| C-slow: everything ×2, delay line 4 b × 62 = 256 bits | no C-slow: 4 b × 31 = 124 bits |
| **≈ 267 FF + 256 delay bits** | **≈ 57 FF + 124 delay bits** |

## Resource and throughput estimate (to replace with an OOC run)
Cell LUT ≈ 100 per PE (4-bit add/compare network ~60, hin adder 11, carry compare + mux ~27, clamp/pointer ~10). Engine
≈ 256 × 100 + 2 walkers (~6k) + control ≈ 35k LUT, against ~60k today and ~27k est. for SW.

| engines | LUT (est.) | GCUPS @ 220 / 250 / 264 MHz (× 0.963 efficiency) |
|---|---|---|
| 8 (today: 523.0) | — | — |
| 12 | ~420k | 651 / 740 / 781 |
| 13 | ~455k | 705 / 801 / 846 |

**Clock is the main risk.** The plain (non-C-slow) SWG cell reached only 308 MHz OOC (≈ 194–237 MHz on the chip). That is
why C-slow was added. v2's cell is narrower (4-bit values, constant compare for open/extend, no D0 chain; the old
worst path was zr/H → D0 → yU → fD), but whether it holds ≥ 250 MHz without C-slow needs the one-CU OOC. If it
doesn't, C-slow can come back on the smaller state (+~70 FF per PE instead of +~130).

**Beyond ~0.85 TCUPS** SWG needs the levers this rebuild doesn't use: a score-only fill with a banded traceback engine
(no pointers or delay line in the main array), adds in DSP blocks, or 2-row PEs.

## Gate 0 result (local, 2026-11-28)
`gate0_model.log`: **9,000 pairs, 0 mismatches**: 5 scorings × kinds sw / adv / affedge × seeds 1–3 × 200 pairs.
Ranges seen set the widths: V/U span [G0, max(s) − G0] (5 bits signed covers every admitted scoring, e.g. [−6, 8] at
2/−4/−4/−2); a/b ≤ −open + 1 (3 bits); clamp threshold ≤ −G0 (≤ 6 seen; the test uses hin < 16); H ≤ 768 seen (11 bits).

## HLS tree (`dphls_swg_v2/`, written 2026-11-28, not compiled yet)
Copy of `dphls_swg_short3cs_a`. Only the fill is new (`src/short_top.cpp`, `CellV2` + `FillIter`); the walker, Gather,
AxiW, loaders (+ the Lq stream), store (2 sets × 4 slots), host and output format are unchanged.
`include/swgshort.h` holds the v2 admission rule. Fill mutants: 1 boundary reset, 4 credit, 8 bubble hold, 9 slot,
12 drop flag, 17 no clamp, 18 no a/b saturation, 19 bottom tie rule, 20 non-strict carry, 21 rows ≥ Lq unmasked;
walker mutants 5, 6, 7, 10, 13 as in swg_short3. Gate 1, chip and card: `notes/RUN_SW_SWG.md`.

## Next
1. HLS fork from `dphls_sw_short` (the walker and Gather from `dphls_swg_short3cs_a`: 4-bit pointer, stock state
   machine, paths to the boundary). csim vs swg_ref with the existing SWG-short csim lists.
2. One NB2 or NB4 CU OOC at VCLK 2.6, plain and C-slow → LUT per engine, Fmax → engine count.

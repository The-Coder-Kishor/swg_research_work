# Plan: SWG with traceback to 1 TCUPS on the U50 (2026-11-29)

## Where we are (from README_PROGRESS.md)
| design | LUT/engine | OOC Fmax | projected | note |
|---|---|---|---|---|
| swg_short3cs_a (built) | ~60k | 377 | **523 measured** | baseline chip, 264 MHz |
| swg_v3_cs (best OOC) | 51.1k | 356 | ~456 (8 engines @ 231) | fill 43.2k = **168 LUT/PE**, 85 % of engine |

v3_cs is not yet better than the built chip: 8 engines at a projected 231 MHz versus 8 engines measured at 264.
The gain has to come from **engine count**, and engine count is limited by the fill.

## What NW-short (2.0 TCUPS) does that SWG does not
dphls_short4: 32 engines (NB8 × NK4), 253 MHz, ~13.5k LUT per engine including I/O.

| | NW-short | SWG v3_cs | ratio |
|---|---|---|---|
| fill LUT/PE | **~30** (7.6k / 256) | 168 | 5.6× |
| cell state | 2-bit differences, 1 recurrence | 5–7 bit x/y/ci/cd/s', 3 recurrences | |
| engines per CU | 8 (CU glue amortized over 8) | 4 | |
| deskew / delay | one 64-bit shift word per row → SRL (448 SRLs) | (check util_hier: FF 48.9k/engine) | |
| placement | whole-CU pblock, keeps out of the SLR0 corner strip | SSI_SpreadLogic_high only | |
| host | `--kb-balance` (calls spread evenly over CUs), 3,125 pairs/call | 1,250 | |

Already shared by both: free-running fill and walker (hls::task), 2 walkers per engine, double-buffered pointer
store (2 sets × slots, fill writes one set while the walker reads the other), back-to-back pairs with no drain.
So **parallelism and double buffering are already in place**. The gap is the area of the PE.

The affine cell will never reach 30 LUT/PE: the fatpe probe measured the affine cell at ~2.5× the linear cell. A
realistic floor is **~75–100 LUT/PE**.

## Target arithmetic
- 1 TCUPS = engines × 256 × f × 0.963.
  - At f = 231 MHz: **17.6 engines**.
  - At 250 MHz: 16.2.
  - At 264 MHz: 15.4.
- Kernel LUT that has routed before: 568k (NW, 40 engines). Plan for ~520k.
  - 16 engines → **≤ 32k LUT/engine**.
  - Minus walkers (2.8k) and CU glue (~1.6k at NB8), that leaves fill ≤ ~27k → **≤ ~105 LUT/PE**.
- Layout: **NB8 × NK2 = 16** (one CU per SLR) or NB6 × NK3 = 18. HBM is not a limit: 3 channels per CU.

## Levers, ranked (expected fill LUT/PE after each, applied in this order)
| # | lever | source | expect | LUT/PE |
|---|---|---|---|---|
| 0 | merge **v3_hacc** (−6.3 %) and **v3_dsp** (−10.6 %) if their OOC confirms | running tracks | −15 % | ~143 |
| 1 | **Narrow every field to the gate-0 widths**: x/y saturate at −open+1 (3 b), V/U 5 b signed, s' 4 b, H only in the column carry and bottom tracker (never per PE). Difference recurrence (Suzuki–Kasahara 2018; ksw2 extz2) | swg_v2 gate-0 model, literature | −20–25 % | ~110 |
| 2 | **Compile-time scoring preset** (one bitstream per scoring, like NW `chase3_const`: −12–15 % LUT, +19 % clock). Constants fold into the compares | NW fixed-scoring row | −15 %, +clock | ~95 |
| 3 | **NB8 per CU**: halves the per-engine CU glue (13k / 4 → 13k / 8) | NW-short | −1.6k/engine | |
| 4 | **Deskew / delay lines as shift words** (SRL, not FF): pointer deskew to the store, query staging | NW short fill128 v2 | FF −, LUT ±0 | |
| 5 | **Placement**: whole-CU pblocks per SLR, keep out of the SLR0 corner strip X6Y0:X7Y0; run 2 directives in parallel; early-abort on placer congestion | NW 1.83→ headline, short4 ROUTING.md | clock +5–10 % | |
| 6 | **Host**: `--kb-balance`, ≥ 3,125 pairs per call | NW-short | efficiency 0.963 → ~0.98 | |
| 7 | (if still short) **2 rows per PE (PE128 × C2)**: shares control, staging and deskew per 2 cells; keep C-slow | NW chase PE256 × C2 | −10–20 % per cell | |
| 8 | (research) **DSP48E2 SIMD FOUR12** for the stage-2 subtracts of several PEs (5,952 DSP; v3_dsp shows the direction) | no published SW use: novel | | |

Expected result after 0–6: ~95 LUT/PE → fill ~24k, engine ~29k → **17 engines × ~240 MHz ≈ 1.0 TCUPS**.
This is borderline, so lever 7 is the reserve.

## Literature check (2026-11)
I found **no published single-FPGA affine SW with full traceback above ~500 GCUPS**. Designs with traceback in the
2020 FPGA-SW survey reach tens to low hundreds of GCUPS. The A100 GPU baseline in GenDP reaches ~193 GCUPS on BSW.
So 523 measured is already at or past the published state of the art, and 1 TCUPS would be a clear first.

Ruled out:
- **Bit-parallel** (GenASM, BitAlign, Myers): unit cost only.
- **WFA hardware**: global alignment, and its cost depends on divergence.
- **Banding / X-drop**: raises alignments/s, not GCUPS. Don't count banded cells as CUPS.

Sources:
- Suzuki & Kasahara, BMC Bioinf. 2018
- ksw2 (lh3/ksw2)
- Darwin GACT, ASPLOS 2018
- GenDP, ISCA 2023
- FPGA-SW survey, arXiv:2002.02394

These citations came from a quick search. Verify them before quoting.

## Gates (unchanged)
- No number counts unless:
  - csim passes with every mutant caught;
  - cosim passes;
  - every card run is exact with no drop flag.
- Report kernel GCUPS = aln/s × 256² / 1e9 on full 256×256 pairs.

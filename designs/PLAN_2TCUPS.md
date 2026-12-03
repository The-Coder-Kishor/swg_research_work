# Plan: SWG with traceback to 2 TCUPS on the U50 (2026-12-01)

Target set by the user on 2026-12-01, after the first on-device result. Same gates as before: bit-exact against
`tools/swg_ref.py`, csim with every mutant caught, cosim, every card run EXACT with no drop flag. Kernel GCUPS =
aln/s × 256² / 1e9 on full 256×256 pairs (no banding, no X-drop: those raise aln/s, not cell updates).

## Where we are
v4_qr on the U50: **16 engines × 256 PEs, 237.3 MHz, 944.6 GCUPS, EXACT**. **2026-12-03: v4_qc (C2, credit words FIFO) 262.6 MHz, 1,043.8 GCUPS, EXACT: new best, chip/OOC ratio 0.73.** Fill efficiency 0.972 (measured).
OOC (NB4 CU): 26.53k LUT/engine, 372 MHz. Chip/OOC clock ratio 0.638.

Per engine, from `out/ooc/swg_v4_qr_nb4_v2.6/util_hier.rpt` (CU = 106.1k LUT, 4 engines):

| part | LUT / engine | share | note |
|---|---|---|---|
| FillTask | 18.8k | 71 % | 73 LUT/PE; 32.7k FF; 64 RAMB36; 128 DSP |
| WalkTask × 2 | 2.8k | 10 % | 1.4k each, one walker per C-slow stream |
| words FIFOs × 2 | 1.6k | 6 % | 8 deep × 256 b window packets to the walkers |
| CU glue / 4 | 3.3k | 13 % | 4 m_axi adapters, LoaderQ/R, Gather, AxiW, control |
| **total** | **26.5k** | | |

## Target arithmetic
2 TCUPS = engines × 256 × f × 0.972, so the engine count needed depends on the chip clock f:

| chip clock | engines | LUT/engine at 440k kernel LUT | at 520k | vs today (26.5k) |
|---|---|---|---|---|
| 237 MHz (today) | 33.9 | 13.0k | 15.3k | −42 % to −51 % |
| 260 MHz | 30.9 | 14.2k | 16.8k | −37 % to −46 % |
| 280 MHz | 28.7 | 15.3k | 18.1k | −32 % to −42 % |
| 300 MHz | 26.8 | 16.4k | 19.4k | −27 % to −38 % |

Where the budgets come from:
- **440k** is the budget the OOC projection uses (`slurm/ooc.sh`). It predicted the v4_qr chip within 1 %. The routed
  v4_qr chip has 426k kernel LUT and 568k LUT in total (65 % of the U50's 872k).
- **520k** is the "plan for" figure in PLAN_1TCUPS.md: the NW-short chip routed 568k kernel LUT. So 520k is reachable
  in principle but has not been shown for this design.

So 2 TCUPS needs **both** axes: about **−30 to −40 % LUT per engine** and **+10 to +25 % chip clock**. One of them
alone is not enough. This is a stretch target: PLAN_1TCUPS.md's literature check found no published single-FPGA
affine SW with traceback above ~500 GCUPS.

Two more resource limits appear above 18 engines:
- **BRAM.** The pointer store is 2 sets × 8 banks × (4 slots × 256 cols) × 128 b = 64 RAMB36 per engine. Measured
  (survey 145569): the dynamic region holds 516 + 512 = 1,028 RAMB36, so **16 engines is the BRAM ceiling** (1,024 used;
  the earlier 1,160 estimate was wrong). Kernel area also has 544 URAM, ~708k LUT, 4,920 DSP. 28–34 engines need
  ≤ ~36 RAMB36 per engine, or part of the store in URAM (640 on the chip, 76 used today).
- **DSP.** 128 per engine × 34 = 4,352 of 5,952: fits.

## Levers, ranked (one change per iteration, as AGENT_LOOP.md)

### Clock (chip / OOC ratio 0.638 → ≥ 0.75)
| # | lever | evidence | test |
|---|---|---|---|
| C1 | **Per-CU pblocks**: CU k → one half (clock-region columns X0-3 / X4-7) of its SLR's dynamic region (`tcl/floorplan_cu.tcl`) | RapidWright on 145360: fill engines spread over up to 13 clock regions | relink the v4_qr XO (no recompile), compare with 237.3 MHz |
| C2 | **DONE (v4_qc): chip 237.3 -> 262.6 MHz, 1,043.8 GCUPS** Register the words-FIFO `full_n` into the fill | chip worst path, −0.881 ns @ 300 | csim + cosim + OOC, then chip |
| C3 | Replicate / pipeline WalkTask `w_phase` | fanout 1,007, longest net class on the chip | same |
| C4 | Per-engine pblocks inside the CU pblock | follows C1 if the CU box is still too spread | relink |

### Memory (needed for > 18 engines)
| # | lever | expect |
|---|---|---|
| M1 | ~~NSLOT 4 → 2~~ **tested 2026-12-01: +13–26 % csim rounds, not kept** (swg_v4_qr/NOTES.md). **NSLOT 4 → 2** (each walker double-buffered instead of 4 slots): 128 b × 512 deep per bank = 2 RAMB36, so 32 per engine. Check first with the csim cycle model (`SHORT_CYCLES=1`) on the adversarial lists: efficiency must stay ≥ 0.96 | −50 % BRAM |
| M2 | **Tested 2026-12-02 (swg_v4_ur it.1-4): exact, +0.5-0.8 % rounds, but -6 to -9 % OOC clock vs v4_qr (2 samples each); parked until the engine is small enough for > 17 engines.** **Pointer store in URAM, both sets in one URAM per bank** (walker reads only the set not being written: +0.5–0.8 % csim rounds, 145573): 16 URAM/engine, BRAM freed; ≤ 34 engines by URAM. Variant swg_v4_ur | **first priority** (also lets CUs fit pblocks, C1) |

### LUT per engine (26.5k → ≤ ~17k)
| # | lever | expect |
|---|---|---|
| A1 | **Re-measure the fill breakdown on the v4_qr base** (the ablation probes last ran on v4_nh: carry 4.6k, s' 3.9k, pointers 2.7k): decides the order of A3–A5 | data |
| A2 | **NB8 per CU inside a CU pblock** (glue 3.3k → ~1.7k per engine). NB8 lost clock before (v4_nh NB8: 287 vs 358 MHz OOC, from routing across 8 engines); C1 tests whether a pblock recovers it | −6 % |
| A3 | **Narrower walker windows**: the words FIFO carries 2 banks × 32 rows × 4 b = 256 b per packet; the walker needs a few rows around its position | −3 to −5 % |
| A4 | **One walker per engine serving both streams** (2 walkers × 1.4k), if walk time allows (≤ 512 steps per pair vs 512 fill cycles per pair per stream) | −5 % |
| A5 | **2 rows per PE (PE128 × 2)**: shares staging, control and deskew per 2 cells, keeps C-slow (PLAN_1TCUPS lever 7) | −10 to −20 % fill |
| A6 | **More of the cell in DSP lanes** where the lanes are wide (v4_ds2 showed 4-bit lanes cost more in DSP + muxes than in fabric, so only wide fields qualify) | research |

## Milestones
1.0 TCUPS (C1–C3 on 16 engines) → 1.25 (M1 + ~20 engines) → 1.5 → 2.0. Report each on the card.

## Rules for this phase
- Unchanged from AGENT_LOOP.md. A chip build is justified when the OOC projection gains ≥ 5 % on the last chip
  build, or for a placement-only experiment (C1/C4), which reuses the XO (`XO=... bash slurm/submit.sh`).

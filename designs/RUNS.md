# Run registry

One row per slurm job or pipeline. Each run also has an entry in its experiment's own notes (column **notes**).
Status: RUNNING / DONE (result) / LOST (quota) / FAILED / CANCELLED. Update the row when a run finishes.

Current best: **v4_qc on the U50, 262.6 MHz, 1,043.8 GCUPS, EXACT** (build 145705, card run 2026-12-03).

## Chip builds and relinks
| job | build name | what | output | notes | status |
|---|---|---|---|---|---|
| 145360 | swg_v4_qr_pe256_nb4_nk4_L256_v251u | v4_qr chip build | dist/…v251u, results/card/…v251u | swg_v4_qr/NOTES.md | DONE: 237.3 MHz, 944.6 GCUPS EXACT |
| 145705 | swg_v4_qc_pe256_nb4_nk4_L256_v251u | v4_qc chip build (credit words FIFO) | dist/…, results/card/… | swg_v4_qc/NOTES.md | DONE: 262.6 MHz, **1,043.8 GCUPS EXACT** (salvaged after quota) |
| 145761 | swg_v4_qr_pe256_nb4_nk4_L256_impx | v4_qr XO relink, AggressiveExplore phys_opt/route/post-route | — | swg_v4_qr/NOTES.md | LOST (died in route, quota) |
| 145762 | swg_v4_qr_pe256_nb4_nk4_L256_pend | mis-submission (PLACE override ignored) | — | swg_v4_qr/NOTES.md | CANCELLED |
| 145763 | swg_v4_qr_pe256_nb4_nk4_L256_pend | v4_qr XO relink, place ExtraNetDelay_high | — | swg_v4_qr/NOTES.md | CANCELLED (hung after quota; routed ~242 MHz) |
| 145942 | swg_v4_qr_pe256_nb4_nk4_L256_impx | rerun of 145761 | builds/…impx → card | swg_v4_qr/NOTES.md | RUNNING |
| 145950 | swg_v4_qc_pe256_nb4_nk4_L256_impx | v4_qc XO relink, AggressiveExplore; routed.dcp feeds hbp chain | builds/…impx → card | swg_v4_qc/NOTES.md | RUNNING |
| (chain) | swg_v4_qc_pe256_nb4_nk4_L256_hbp | v4_qc XO relink with hard-block placement (FLOORPLAN=hbp) | builds/…hbp → card | tools/hbp/NOTES.md | WAITING for 145950 |

## OOC (single CU, NB4 unless noted)
| job | output dir (out/ooc/) | what | notes | status |
|---|---|---|---|---|
| 145682 | swg_v4_qc_nb4_v2.6 | v4_qc | swg_v4_qc/NOTES.md | DONE: 360 MHz, 27.26k LUT/engine |
| 145764 → **145935** | swg_v4_qc_nb4_v2.7 | v4_qc second sample (noise) | swg_v4_qc/NOTES.md | LOST → RUNNING |
| 145765 → **145936** | swg_v4_qr_nb4_v2.6_h350 | v4_qr, HLS clock 350 MHz | swg_v4_qr/NOTES.md | LOST → RUNNING |
| 145766 → **145937** | swg_v4_qr_nb4_v2.6_h400 | v4_qr, HLS clock 400 MHz | swg_v4_qr/NOTES.md | LOST → RUNNING |
| 145776 → **145938** | swg_v4_nw_nb4_v2.6 | v4_nw: 32-row walker windows (A3) | swg_v4_nw/NOTES.md | LOST → RUNNING |
| 145782 → **145939** | swg_v4_it_nb4_v2.6 | v4_it: in_tok split per 32-PE group | swg_v4_it/NOTES.md | LOST → RUNNING |
| 145787 → **145940** | swg_v4_wp_nb4_v2.6 | v4_wp: walker phase fan-out (C3) | swg_v4_wp/NOTES.md | LOST → RUNNING |
| 145793 → **145941** | swg_v4_pw_nb4_v2.6 | v4_pw: st_pws as 8 per-bank registers | swg_v4_pw/NOTES.md | LOST → RUNNING |

## csim / cosim / cycle-model (all on v4_qr base)
| design | csim | cosim | slot_probe | status |
|---|---|---|---|---|
| v4_qc | 145680 | 145681 | — | PASS / PASS |
| v4_nw | 145772 | 145775 (+ duplicate 145781) | 145770 (WR32), 145771 (WR16) | PASS / PASS; rounds +0.02-0.04 % |
| v4_it | 145773 | 145774 | — | PASS / PASS |
| v4_wp | 145778 (rejected try: 145768) | 145779 (rejected try: 145769) | — | PASS / PASS |
| v4_pw | 145784 | 145785 | — | PASS / PASS |

## Placement experiments
| job | what | output | notes | status |
|---|---|---|---|---|
| 145956 | hbp export of v4_qc OOC CU | out/hbp/ooc_qc | tools/hbp/NOTES.md | DONE: 0 cascades |
| 145957 | hbp OOC A/B: control (Vivado only) | out/hbp/ooc_qc_run_ctrl | tools/hbp/NOTES.md | RUNNING |
| 145958 | hbp OOC A/B: hard-block placement | out/hbp/ooc_qc_run_hbp | tools/hbp/NOTES.md | RUNNING |
| 145963, 145964 | DREAMPlaceFPGA: RapidWright conversion of the CU; build | tools/dreamplace/ | tools/dreamplace/NOTES.md | RUNNING (agent) |

## Card runs (node08 U50 0000:02:00.1)
| build | log | status |
|---|---|---|
| swg_v4_qr_pe256_nb4_nk4_L256_v251u | results/card/…/card.log | EXACT, 944.6 GCUPS |
| swg_v4_qc_pe256_nb4_nk4_L256_v251u | logs/card_swg_v4_qc_v251u.log (first try killed: …_killed.log) | EXACT, **1,043.8 GCUPS** |

## Housekeeping
| job | what | status |
|---|---|---|
| 145934 | salvage v4_qc bundle on node06 (run/salvage_link.sh) | DONE |
| 145943-145947 | delete stale build scratch on node03/06/07 | 145944/145945/145946 DONE, 145943/145947 PENDING |

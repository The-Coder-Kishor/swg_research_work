Stock DP-HLS local affine (SWG) tree for the 256 bp baseline (2026-12-10).
Copied from the course project's dphls_local_affine_fast/ (the tree its stock L2048 build used, notes/local_affine/RESULTS.md §1):
upstream kernel_local_affine.cpp byte-identical, upstream compile_configs params.h (+ type-only changes listed in its header).
All course "fast" cuts are #if-guarded and OFF here: built only with -DTB_SCHEME=0 (per-PE pointer banks), no FAST_*, no LONG_TILE.
Build: slurm/build_dphls_stock.sh. Not part of the swg_v4 line.

## NOTES

### 2026-12-10 builds and card run (S1 / S2 in designs/RUNS.md)
- S1 = slurm 147312 built **PE64 NB4 NK6** (builds/la_stock_pe64_nb4_nk6_L256; 6 CUs × 4 pairs per call, CU k on
  HBM[3k..3k+2]); link auto-scaled the DATA clock 300 → **132.8 MHz** (AUTO-FREQ-SCALING-04).
- S2 = slurm 147313 (PE128 NB4 NK6) **failed placement**: 1,138,125 LUT needed > 870,720 available on the U50.
- `params.h` still defines FAST_INIT_ZERO (constant initial row/column vectors, value-identical to upstream
  InitializeScores); every other course cut is off in this build (no LONG_TILE, no FAST_IO, TB_SCHEME=0).
- Rerun the card measurement (login node; ssh to node08, card lock, guard 75 W / 6.25 A / 85 °C, park on vadd):
  `bash run/card_dphls_stock.sh la_stock_pe64_nb4_nk6_L256`
  (run/card_dphls_stock_remote.sh runs on node08). Host: course_work/host/host_la_evloop.cpp built on node08 without
  LONG_TILE (`-DTYPE_FRAC_BITS=4`, int16 lengths/indices), `--mode evloop --pin 2 --inflight 64`. Oracle: stock
  course_work/tools/swg_ref.py (`--pe 64 --int-bits 12`, NINF −1024, compare `--ignore-score`). Sets: mix 10000 s2,
  edge s4, affedge 1000 s4, adv 2000 s7 (reps 1) and full 200,000 × 256×256 s3 (reps 11 + a 30 s power phase).
  Results: results/card/la_stock_pe64_nb4_nk6_L256/ (card.log, power_guard.csv, run/*.json; tput_full_*.json has
  gcups_kernel and mhz and is what tools/paper_figs.py reports).

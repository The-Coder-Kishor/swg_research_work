Stock DP-HLS local affine (SWG) tree for the 256 bp baseline (2026-12-10).
Copied from the course project's dphls_local_affine_fast/ (the tree its stock L2048 build used, notes/local_affine/RESULTS.md §1):
upstream kernel_local_affine.cpp byte-identical, upstream compile_configs params.h (+ type-only changes listed in its header).
All course "fast" cuts are #if-guarded and OFF here: built only with -DTB_SCHEME=0 (per-PE pointer banks), no FAST_*, no LONG_TILE.
Build: slurm/build_dphls_stock.sh. Not part of the swg_v4 line.

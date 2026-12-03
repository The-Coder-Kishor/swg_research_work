# swg_v4_qn: v4_qc + v4_nw (1-bank walker windows)
Port of thread D's OOC winner (v4_nw: 383 MHz, 23.72k LUT/engine vs v4_qr 362-372 MHz, 26.53k) onto the current best
v4_qc (credit FIFO, 1,043.8 GCUPS at 262.6 MHz). Made by applying the v4_qr -> v4_nw diff to v4_qc (patch, all hunks
applied; the credit code and the window width are independent). csim list copied from v4_qc (unchanged).
- Why it should help on chip: smaller walker and FIFO (128-b packets), less to spread per engine; the words FIFO path
  that the credit change already shortened gets narrower muxes.
- csim 146019, cosim 146020, OOC 146021 (out/ooc/swg_v4_qn_nb4_v2.6). Chip build 146025 (afterok csim + cosim,
  SAVE_DCP=1) -> run/build_rw_card.sh (logs/pipe_swg_v4_qn.log) -> RapidWright -> card.
- csim **CSIM_PASS (46 runs)**, mutants caught; cosim **COSIM_PASS** (PE64 mix n50). Chip build running.
- OOC 146021: CU 95.0k LUT = **23.76k/engine**, **379 MHz** (v4_qc 360 / 364). Chip build 146025 running.

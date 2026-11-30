# swg_v4_ax: swg_v4_dsph + slimmer m_axi adapters (one change)
v4_dsph NB4 (144018) util_hier: CU 106.9k = 4 x FillTask 18.8k + 8 x WalkTask 1.4k + 8 x words FIFO 0.79k + ~13.5k shared,
of which the four m_axi adapters are ~4.9k (gmem0 1.3k, gmem1 0.8k, gmem2 1.6k, gmem3 1.2k) plus their LUTRAM FIFOs. The
kernel uses ~1-2 % of HBM bandwidth, so the default 16 outstanding / 256-beat bursts are oversized. Change: read bundles
num_read_outstanding = 4, max_read_burst_length = 16 (write side 1 / 2, unused); gmem2 (write) num_write_outstanding = 4,
max_write_burst_length = 16 (read side 1 / 2). Target: 1 TCUPS at ~363 MHz needs ~25.6k LUT/engine (-4 %).
csim list = v4_dsph's (copy).
## Log
- csim 144218: **CSIM_PASS (46 runs)** (abort = MUT1 SWG_RANGE run, expected). cosim 144219: **COSIM_PASS** (50/50). OOC NB4 144220 running.

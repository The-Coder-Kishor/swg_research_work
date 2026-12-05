# swg_v4_rm: v4_rl with references on the gmem1 m_axi bundle

- **Change (one):** `references` moves from its own bundle (gmem3) to gmem1, which already carries query_lengths,
  reference_lengths and penalties. slurm/build.sh maps references to that bundle's HBM bank (b+1).
- **Why:** 20 engines need NB = 2 (FAST_TBOUT=3 wants a power-of-two NB; NB=5 failed, 146261) x 10 CUs. With 4
  bundles per CU that is 40 HBM switch ports; the U50 HBM switch has 32 (+1 host), link 146268 failed. With 3
  bundles: 30 ports.
- **Why it should not cost throughput:** LoaderR is the only reader of references and also of the lengths; inside
  one dataflow process its reads were already sequential, so sharing the AXI adapter adds no serialisation.
  Bandwidth per CU is far below one HBM port (a few hundred bytes per 65k-cell alignment).
- **Runs (2026-12-06):** 146269 csim, 146270 csynth, 146271 OOC, 146272 chip build of the 20-engine preset v4_rm20
  (after csim), 146273 cosim (preset v4_rm, NB4 NK4 parameters).
- **Win condition:** chip clock above 235 MHz (20 x 235 = 16 x 293.5) at a card peak under the guard limits.

# swg_v4_nw: swg_v4_qr + one-bank walker packets (PLAN_2TCUPS A3, one change)
v4_qr's fill -> walker `words` packet is 2 banks x 32 rows x 4 b = 256 b (+3 b epoch); each words FIFO is ~800 LUT,
~650 of it the 259-b read mux / output stage (swg_v4_fifo/NOTES.md), plus 3 x 256-b window registers and a 64:1
alignment shifter per walker.
On paper: a walker step only reads the current row and moves up or left, so it never needs rows below its position.
The 64-row window gave 31-62 up-moves per window, which is 31 per re-request in steady state. A window aligned to the
32-row bank that holds the current row gives 32 per re-request in steady state. Only a walk's first window can be
shorter (r % 32 + 1 up-moves), which adds at most about one extra re-request per walk.
Change: `SWG_WR` rows per packet (default 32 = one bank; 16 = half a bank, probe only). spkt_t = 128 + 3 b. Fill
sends bk[h] (no bk[g-1] / g==0 mux). The walker's rr is WR_LOG bits, rr = r % WR, and the current row is the top nibble.
It restarts on a move up from rr == 0 (v4_qr: rr == 1 of 64). sreq_t.g is a 5-bit window index. All MUT sites unchanged.
## Log
- Slot probe (csim cycle model, NB1, 2,000 pairs, rounds), vs v4_qr 556,497 / 552,249 / 557,313 (full / adv / mix):
  - WR=32 (145770): 556,660 / 552,376 / 557,528 = +0.03 / +0.02 / +0.04 %. Walkers at 1/3 speed: 895,368 / 583,080 /
    873,278 (v4_qr 879,667 / ~577k / 855,413: about +2 %). All exact, 0 flags.
  - WR=16 (145771, -DSWG_WR=16): 558,372 / 553,567 / 559,728 = +0.34 / +0.24 / +0.43 %. At 1/3 speed: 1,051,156 /
    630,069 / 1,034,056 (+19-21 %). Exact, but little walker-speed margin; not the default.
- csim 145772: **CSIM_PASS (46 runs)**, MUT runs all fail as required.
- cosim 145775 and OOC 145776 submitted by parent in parallel with csim 145772 (OOC result counts only if csim + cosim pass).
- cosim 145775: COSIM_PASS (PE64 mix n50). OOC 145776 pending.
- OOC 145776 lost to the /home quota incident (reports 0 bytes). Rerun **OOC 145938** (out/ooc/swg_v4_nw_nb4_v2.6), running.
- OOC 145938 (VCLK 2.6): CU 94.9k LUT = **23.72k/engine (−2.8k, −10.6 % vs v4_qr 26.53k)**, walker 1.58k → 0.82k; **383 MHz** (WNS −0.012, 2 failing endpoints; v4_qr 362-372). Worst path now st_alive (fill), not the walker. Best OOC result so far → port onto v4_qc.
- Ported onto v4_qc: see designs/swg_v4_qx and designs/swg_v4_qn (RUNS.md thread J).

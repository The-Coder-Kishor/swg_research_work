# swg_v4_pw: swg_v4_qr + store phase st_pws really split per bank (one change)

## 2026-12-02: pw.1
- Why: v4_fo's per-bank store register stage (`st.pws[g] = s2` for each of the SNBK store banks) was merged by HLS
  into one register (st_pws_reg_39860) because every copy has the same input (s2 = ~ph, a free-running toggle).
  So the set select of all store BRAM writes (2 sets x SNBK banks; write enables / data steering) still hung off one
  flop. v4_qr OOC worst path: st_pws -> store BRAM (-0.091); v4_qc OOC worst path starts at st_pws_..._pp0_iter1_reg.
- Change: `st.pws[g] = s2 | !st.rp2[top]` (top = last PE of group g). pws[g] is read only when pwv[g] (= rp2[top],
  registered in the same cycle) is set, so on a valid column it is s2 exactly as before; on an invalid column its
  value is unused. The OR with a per-group signal makes the SNBK copies distinct functions (same trick as v4_it's qe[g]).
  Cycle behaviour unchanged. No MUT site touched.
## Log
- csim 145784: **CSIM_PASS (46 runs)** (the one abort is the expected MUT1 SWG_RANGE run).
- cosim 145785 (PE64, 2 groups): **COSIM_PASS**, 50/50 pairs, 0 mismatches; FillLoop Final II = 1, depth 3.
- OOC NB4 145793 submitted (pending). HLS RTL of that run (FillTask_0_s.v) has 8 distinct 1-b registers
  st_pws_fu_1190, st_pws_46..52_fu_*, each `<= (st_rp2_<top_g>_reg ^ 1) | s2_reg_318402_pp0_iter1_reg` with its own
  group's rp2 register (2840, 2872, ..., 3064 = PE 31, 63, ..., 255), and each used only in its own bank's two store
  predicates (pwv & pws == 0 / == 1). Before: one st_pws_reg_39860 for all banks. s2 itself now fans out to just 8 ORs.
- OOC 145793 lost to the /home quota incident (reports 0 bytes). Rerun **OOC 145941** (out/ooc/swg_v4_pw_nb4_v2.6), running.
- OOC 145941 (VCLK 2.6): 26.54k LUT/engine, **376 MHz** (WNS −0.062, 17 failing): small gain inside noise; pws is no longer the worst start point. Ported together with v4_nw.
- Ported onto v4_qc: see designs/swg_v4_qx (RUNS.md thread J).

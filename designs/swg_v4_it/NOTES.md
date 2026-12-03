# swg_v4_it: swg_v4_qr + per-group q_next load enable (in_tok fan-out cut, one change)

## 2026-12-02: it.1
- Why: on the routed v4_qr chip (145360, 237.3 MHz; out/rw/swg_v4_qr_pe256_nb4_nk4_L256_v251u_chip/rw_report.txt)
  FillTask_*/in_tok_reg_40446 drives ~756 loads per engine and has the most routed PIPs of any net (~4.0-4.5k). In the
  HLS RTL it is the iteration-1 pipeline copy of in_tok and selects every q_next ring mux:
  `qn1_n[i] = in_tok ? qa[i] : qn0[i]` (255 live PEs x 3 bits), plus a_qcnt / qfull / hq / tki.
- Change: the q_next load moves one cycle later, into the qn1 -> qn0 move of the token's stream, from qb (that stream's
  staging chain; the token turn never shifts it, because the shift decided two turns earlier needed !qfull and the token
  needs qfull). Enable per group of SG = 32 PEs: `qe[g] = in_tok || tk1[32g + 31]` (registered). The tk1 term fires
  once per pair, right after the token has passed group g (every PE in it has already read q_next), so the extra load is
  harmless; it makes the SNBK copies genuinely distinct registers that HLS / Vivado cannot merge. Each now drives
  32 x 3 = 96 qn muxes; in_tok keeps ~SNBK + qcnt/qfull/hq/tki/PE-0 loads. PE 1 reads qn0[1] the cycle after the load.
  Cycle behaviour unchanged (same columns, same timing). No MUT site touched.
- st_bep (fanout 549, 4,144 PIPs) is not the same mechanism (bottom tracker -> walker job issue, jpk/jpend + stream
  write control), so not changed here; candidate for a later iteration.
## Log
- csim 145773: **CSIM_PASS (46 runs)**, 16 mutant runs caught (the one abort is the expected MUT1 SWG_RANGE run).
- cosim 145774 (PE64, 2 groups): **COSIM_PASS**, 50/50 pairs, 0 mismatches; FillLoop Final II = 1, depth 3 (same 12
  HLS 200-887 words-FIFO warnings as v4_qr's cosim log).
- OOC NB4 145782 submitted (pending).
- OOC 145782 lost to the /home quota incident (reports 0 bytes). Rerun **OOC 145939** (out/ooc/swg_v4_it_nb4_v2.6), running.
- OOC 145939 (VCLK 2.6): 26.80k LUT/engine, **360 MHz** (WNS −0.178, 274 failing): no gain vs v4_qr (362-372). The worst paths now start at replicated pipeline enables (ap_enable_reg_pp0_iter2_rep). CLOSED, not ported.

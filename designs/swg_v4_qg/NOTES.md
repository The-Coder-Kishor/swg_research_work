swg_v4_qg: v4_qx + store read gated to the needed bank
- Hypothesis: qx reads all SNBK=8 banks (32 RAMB36) of a set per walker packet and keeps bank h; gating each bank's
  read to g == h cuts store read activity ~8x -> lower BRAM dynamic power (card is slot-power bound).
- Change: src/short_top.cpp FillIter read: loop with if (hb == g) bw = mem[s][g][ad]. Nothing else.
- csim 146171 CSIM_PASS (46 runs). cosim 146172 COSIM_PASS, OOC 146173, chip 146177 (after csim+cosim) running.
- Keep if: OOC clock not worse and card power at a fixed clock lower (tools/power_sweep.sh vs qx's table).
- OOC 146173: 357 MHz (qx 359), but CU LUT 95,629 -> 106,924 (+11.8 %) and FF +5.5k: the per-bank gated read is not
  free in HLS. Chip 146177 kept only to measure card power (BRAM read savings vs extra logic); likely revert.
- Chip 146177: 278.3 MHz (qx 273.3), CU 105.5k LUT (+11 %). Bundle renamed (stale BUILD_NAME produced
  swg_v2_pe256_nb4_nk6_L256). Card power sweep pending to decide.

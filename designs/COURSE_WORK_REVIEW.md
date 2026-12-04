# course_work review (2026-12-05): what transfers to the swg_v4 line

course_work/ is the earlier project (DP-HLS based). Its ~3 TCUPS row is **NW short** (2,968 GCUPS, linear gap, 40
engines x 256 PEs, 300 MHz). Its best SWG short rows are 831.6 (fixed scoring, 12 engines) and 1,053.7 GCUPS
(swg_v4_ckp, 16 engines, a sibling of our v4_qc). Our v4_qx (1,082.8) is already ahead of every course SWG row.

## Why NW short reaches 3 TCUPS and SWG does not
| | NW short (dphls_short4_clk) | v4_qx |
|---|---|---|
| cell | 2 x 3-bit differences, 1 stage, no C-slow | 3 recurrences (H/E/F), 2-way C-slow, DSP column carry |
| local max | none (global: traceback starts at the corner) | 128 DSP/engine column carry + bottom tracker |
| pointer | 2 b | 4 b |
| store | 16 RAMB36/engine | 64 RAMB36/engine (the 16-engine BRAM cap) |
| LUT/engine | ~13.5k | ~23.8k |
| energy (xbutil) | 45.2 W at 2,766 GCUPS: 16.3 pJ/cell, ~6 above idle | 62.2 W at ~995: 62.5 pJ/cell, ~34 above idle |

The U50 is slot-power bound (designs/CARD_FAILURE.md), so energy per cell, not timing, is the figure of merit:
GCUPS_max ~ (66 W - idle) / (pJ per cell). 2 TCUPS needs <= ~18 pJ/cell above idle; we are at ~34. Linear-gap NW is
intrinsically 3-5x cheaper per cell; affine local alignment cannot copy its cell.

## Transferable ideas, ranked (experiments started 2026-12-05)
1. **Bin flag relocation, "lemma A"** (course SWG-long designs, exact on the card at 2/-3/-2/-1): a cell stores its
   outgoing gap flags; LEFT forces nI = extend and UP forces nD = extend -> 8 codes, 3 b/cell. Store 64 -> 48
   RAMB36/engine (BRAM 99 % -> 75 %), -4 flag regs/PE, deskew and walker windows -25 %. -> **v4_rl**.
   (Radix-3 relocation, "lemma B", needs mismatch > 2 x extend and fails at 2/-3/-2/-1 and BWA-MEM: not usable.)
2. **Store read gated to one bank** (found while comparing, not in course_work): qx reads all 8 banks (32 RAMB36)
   per walker packet and keeps one. -> **v4_qg** (power).
3. **FRP pipeline on the fill loop** (course ckp CK_FRP, never measured): qx's worst path is the fill pipeline-enable
   replica; FRP removes that enable net. -> **v4_qf** (clock, maybe enable-toggle power).
4. Measure the course ckp bundles with tools/power_sweep.sh (same method as qx) to see whether ckp's lower reported
   power is real or the course harness's duty cycle. Card needed (currently in use by another user).
5. BWA-MEM fixed-scoring row: in ckp it drew ~12 % less power than 2/-3/-2/-1 (data-dependent switching).
6. Clock-only fixes qx lacks (walker staging / no-reset / look-ahead, FSM tie, merge task, wide AxiW, slot credit
   register): small, target paths just behind the fill's; no power gain. Later.
7. Not useful under our limits: radix-3 (no gain at 256 bp), pointers to HBM (bandwidth), NSLOT 2 (+13-26 %
   cycles), URAM store (-6-9 % clock, tried as un/ur/uh), restamp/clock lift (we are power capped), hbp/impx
   relinks and ExtraNetDelay_high (+4.5-5 W).

Longer term (2 TCUPS needs ~2x less energy per cell): the C-slow pipeline registers (~160 FF/PE vs NW's ~22) and the
max-tracking carry are the largest per-cell energy items.

# Why two v4_qc builds crash the U50 while the others run (analysis, 2026-12-04)

## The evidence
| build (XO) | link settings | kernel MHz | hbm_aclk | card |
|---|---|---|---|---|
| v4_qr impx (qr XO) | impx | 243.1 | 450, WNS −0.077 | clean, 964.6 GCUPS |
| v4_qc v251u (qc XO) | default | 262.6 | 426, WNS −0.121 | clean, 1,043.8 / 1,044.3 |
| v4_un (un XO) | default | 247.8 | 389 | clean, 984.4 |
| v4_qx (qx XO) | default | 273.3 | 450, WNS +0.001 | clean, 1,082.8 |
| **v4_qc impx** (qc XO) | impx | 271.1 | 450, +0.001 | **3/3 crash** |
| **v4_qc hbp** (qc XO) | impx + hbp | 292.7 | 450, +0.022 | **crash, card latched** |

Ruled out:
- **HBM clock at 450 MHz:** v4_qx runs it at 450 with +0.001 ns and is clean.
- **Clock-crossing timing:** every kernel↔HBM↔DMA inter-clock path has ≥0.7 ns slack in all builds.
- **The impx link settings alone:** v4_qr impx is clean.
- **Logic errors:** all correctness sets of both failing builds are EXACT, so the logic computes right.

How each failure looks (host code: sync_in → warm-up pass → 11 kernel-only passes → 11 × [sync_in, pass, sync_out]):
- **impx:** warm-up + 11 passes complete at the normal 12.1 ms. The crash is at the first end-to-end sync_in (host→HBM
  DMA): SIGBUS / "unable to sync BO". Firewall: DATA_H2C ERRS_RID|ERRS_BRESP, i.e. the DMA's writes into HBM got no
  valid response.
- **hbp:** the warm-up pass, the first sustained full load, takes 0.5095 s on all 4 CUs at once (normal 0.0121 s),
  then "unable to sync BO: Input/output error". Afterwards xclmgmt logged "Critical temperature or power event, kernel
  clocks have been stopped", latched until an admin reset.
- **Correctness runs pass in both:** they are short (kb 64, < 1 ms of kernel time per call). The crashes need the
  tput load: kb 3125, all 16 engines busy back to back.

## The most consistent explanation: the card's power/clock protection fires under full load
1. **What a clock shutdown stops:** the card management controller (CMC) stops the ULP clocks when power or
   temperature crosses its critical limit. In this shell the HBM clock generator (clkwiz_hbm) sits inside the same
   ulp_ucs clock block as the kernel clocks (seen in the power report hierarchy). If the shutdown also gates it (not yet confirmed from AMD docs), then with hbm_aclk stopped a host DMA into HBM gets no write response,
   which is exactly the DATA_H2C BRESP/RID firewall error of the impx crash. With the kernel clock stopped, all CUs
   stall together, which is the hbp crash. Then xclmgmt's 5 s health check marks the card for reset: the host's
   mapped buffers die (SIGBUS, sync errors).
2. **It fits the ordering by power, not by clock alone:**
   - qc and qx are the same engine count, but qc's walkers are twice as wide: 2-bank 256-bit windows (768 register
     bits per walker vs 384), 256-bit FIFOs, and the 1,007-load walker-phase net and the shared store-write-set
     register, both removed in qx. That is ~2.8k more LUT per engine, much of it switching every cycle.
   - So qc at 271 MHz plausibly draws more than qx at 273. The impx relink also replicates high-fanout drivers,
     which adds switching.
   - Order: qc@262.6 passes, qc-impx@271 trips at the end of the burst, qc-hbp@292.7 trips within the first pass.
     A power limit between qc@262.6 and qc@271 explains all three. qx@273 passing says qx is under that limit too.
3. **Why it is sudden, not thermal:** the hbp trip came within ~0.5 s of load start, too fast for temperature. That
   points to a current limit: a 12 V slot-current or VCCINT regulator over-current, as 4,096 PEs start switching at
   once.
4. **What it does not explain yet:**
   - The critical-event lines we saw are from after my retries and a user-side hot reset (the kernel log had wrapped,
     and kern.log is root-only). The first trigger is inferred, not seen.
   - The impx crash shows no 0.5 s stall, so its trip would have come at the end of the burst.
   - Confirming needs the power numbers below, or `sudo grep -B5 "Critical temperature" /var/log/kern.log*` on node08.

## What decides it (running)
- Vivado power estimates (tcl/power_report.tcl), vectorless at 12.5 % toggle, kernel at 300 MHz: qx 44.9 W on-chip,
  qx-hbp 47.0 W (4 kernels ~26 W, HBM subsystem ~9 W, clocks 5.6 W). The systolic array toggles well above 12.5 %;
  jobs 146143 / 146144 rerun qx-hbp at 25 % / 40 % toggle, and 146145 does qc v251u for the qc-vs-qx difference.
- Measured sustained power vs clock: run/card_ramp.sh → tools/power_sweep.sh. Each run is: xclbin loaded idle 3 s,
  then 5 s of back-to-back kernel passes, sampled by run/card_guard.sh.
  - v4_qx at 150/200/230/250 MHz and v4_qc at 200/230/250 MHz, all below anything that has failed.
  - Clocks are lowered in the xclbin's clock section, which is timing-safe.
  - A straight-line fit of power vs clock then predicts qc@271, qc@292.7, qx@273 and qx@300 before any of them
    runs again.
- If qx@300 is predicted over the limit, it runs at the highest clock that is under it. Lowering the clock is
  timing-safe, so that build is still usable.

## Vivado power estimates (done; vectorless, all at the DCP's 300 MHz kernel constraint)
| DCP | on-chip W | 4 kernels W | HBM subsystem (hmss) W | VCCINT A |
|---|---|---|---|---|
| v4_qc v251u (the XO of both failing builds) | 45.3 | 23.9 | 9.2 | 38.9 |
| v4_qx | 44.9 | 23.8 | 9.1 | 38.4 |
| v4_qx hbp | 47.0 | 25.7 | 9.1 | 40.8 |
| v4_qx hbp, default toggle 25 % / 40 % | 47.0 / 47.2 | 25.5 | 9.2 | 40.9 / 41.1 |

- **The toggle setting changed almost nothing:** `-default_toggle_rate` only reaches primary inputs and undriven nets;
  the internal activity is still propagated at Vivado's defaults. So these numbers are a floor, not a full-load value.
- **Platform power budget:** 63 W on-chip (the U50 default is 60). All estimates are inside it, by about 16 W.
- **The model shows no qc-vs-qx difference** (45.3 vs 44.9 W at the same clock), which weakens point 2 above (qc draws
  more per MHz). Vectorless estimates miss data-dependent switching, so only the card measurement settles it.
- **Hard-block placement costs about +2 W** (+1.9 W kernel), probably from denser local routing.

## vadd board check after the admin reset (2026-12-04 12:20 IST): FAILED
- tools/vadd (1 CU, c = a + b, 16 M elements, 64 MB per buffer), built 146140 with the same platform copy.
  Before the run: 11.8 W, 34 C, firewall GOOD. After: 14.6 W, 39 C, firewall GOOD.
- Host: "unable to sync BO: Input/output error" on the first host→card copy, before any kernel ran.
- node08 driver log: `xdma_xfer_fastpath: Wait for request timed out`, then the H2C0 engine dump:
  - status 0x6 = descriptor stopped + completed, completed_desc_count 0x840 = 2,112, i.e. all of the 64 MB
    transfer's descriptors;
  - channel_int_pending = 1.
- **What that means:** the DMA engine finished the copy, but the driver never got (or never serviced) the completion
  interrupt. It waited 10 s and failed the copy. No kernel, no load, no power involved, and the firewall stays GOOD.
  So the card is not healthy yet: host↔card interrupt delivery is broken after the reset. That is a PCIe / driver
  state problem (MSI-X after a hot reset), fixed by a driver reload or a node power cycle, both root-only.
- This may also bear on the earlier crashes (every one surfaced as a failed BO sync), but those happened before any
  reset, so it does not by itself explain them.
- Retries, same day: vadd at 16 M elements (logs/vadd_try2.log) and at 1,024 elements, one 4 KB descriptor
  (logs/vadd_try3_n1024.log). Both fail the same way:
  - the H2C status is 0x6 (completed) and completed_desc_count matches the transfer;
  - channel_int_pending = 1, then "Wait for request timed out".
  No driver reload or reboot had happened (node08 uptime 2 d 18 h, xocl / xclmgmt still loaded since boot). The
  fault does not depend on transfer size: every DMA completion interrupt is lost.
- Try 4 (logs/vadd_try4.log): same failure; node08 not rebooted, drivers not reloaded. /proc/interrupts on node08:
  every xocl MSI-X vector (IRQ 102-121…) has a count of **0**. No interrupt from the card has reached the host since
  the vectors were registered after the reset. This confirms that interrupt delivery is broken; it needs root
  (driver reload or power cycle).

## Card recovered (2026-12-04 ~08:28 GMT, after the lab assistant's restart)
- vadd n=1,024 (run by the user) and n=16,777,216 (64 MB buffers, 59.8 ms kernel): **PASS, 0 mismatches**.
- xocl interrupt count rose 5 → 16 across the run, so DMA completion interrupts are delivered again.
- 11.7 W / 35 C idle before loading, 14.6 W / 40 C with the vadd xclbin loaded.
- node08 was not rebooted (uptime 2 d 18 h); the restart was card/driver-level.
- xbutil validate: only pcie-link and sc-version run. verify / dma / iops / mem-bw / p2p are skipped because no U50
  test xclbins are installed (/opt/xilinx/firmware has only vck5000), so validate cannot check DMA on this node.
- The firewall now reads `Level 5 DATA_H2C: 0x20000 (RECS_AWREADY_MAX_WAIT)` before and after the vadd runs.
  - RECS_* bits are recorded warnings; the trip bits (ERRS_*) are clear.
  - It means a host→HBM DMA write address once waited the maximum time for AWREADY, i.e. the memory side stopped
    accepting writes. It was already set before these runs, so it is left over from the stuck period.
  - It is the same path (DATA_H2C into HBM) as the v4_qc impx crash, consistent with the HBM side stalling.
- Card runs stay paused (user request) until a go-ahead; next would be the power sweeps (RAMP_SWEEP=1 run/card_ramp.sh).

## Measured: sustained power vs kernel clock (tools/power_sweep.sh, 2026-12-04 15:30 IST)
5 s of back-to-back kernel passes (kb 3125, 16 engines). The clock is lowered in the xclbin, which is timing-safe.
Board power and the 12 V slot current are as reported by xbutil (CMC).

| design | MHz | idle W | load W | 12 V A | VCCINT A | FPGA C |
|---|---|---|---|---|---|---|
| v4_qx | 150 | 23.6 | 41.9 | 3.28 | 29.3 | 39 |
| v4_qx | 200 | 25.8 | 51.4 | 4.05 | 37.9 | 44 |
| v4_qx | 230 | 27.3 | 57.6 | 4.55 | 43.1 | 49 |
| v4_qx | 250 | 28.5 | 62.2 | 4.92 | 47.1 | 53 |
| v4_qc | 200 | 27.2 | 54.7 | 4.32 | 40.6 | 56 |
| v4_qc | 230 | 28.6 | 61.1 | 4.84 | 46.1 | 58 |
| v4_qc | 250 | — | **65.7 → guard trip** | **5.21** | 49.9 | 59 |

**Findings:**
1. **Power is linear in the clock:** about 0.20 W/MHz for v4_qx and 0.22 W/MHz for v4_qc, about 0.018 A/MHz on 12 V.
   - The design draws far more than Vivado's vectorless estimate (about 45 W at 300 MHz on-chip). Measured, it is
     already 62 W at 250 MHz.
2. **v4_qc draws about 3.3 W more than v4_qx at the same clock** (54.7 vs 51.4 W at 200, 61.1 vs 57.6 at 230). So
   qc's wider walkers do cost power; the vectorless model missed it.
3. **The crash threshold is the PCIe slot's 12 V limit** (CEM: 5.5 A = 66 W; the U50 takes all its power from the
   slot). Extrapolating the 12 V fit, adding a little for the short tput bursts:

   | build | 12 V A | card |
   |---|---|---|
   | v4_qx @ 273.3 | ≈ 5.35 | OK |
   | v4_qc @ 262.6 | ≈ 5.43 | OK |
   | v4_qc impx @ 271.1 | ≈ 5.58 | crashed |
   | v4_qc hbp @ 292.7 | ≈ 5.97 | crashed fast |
   | v4_qx @ 300 | ≈ 5.85 | would crash |

   Every crash is above ~5.5 A and every clean run below it.
4. **Killing the host does not stop running CUs.** After the guard trip the card stayed at 57 W, and the FPGA
   heated from 59 to 76 °C with no host attached, until another xclbin was loaded (`xbutil program` with the vadd
   xclbin: 17 W at once). This is probably how the hbp crash escalated to the latched critical shutdown.
   - Fixed: the guard now loads the vadd xclbin after killing the host.
   - card_remote.sh and power_sweep.sh park the card on vadd after every run (~15 W instead of 23-28 W idle with
     the SWG xclbin).

**Consequence: at 16 engines on the U50 the clock is capped by slot power, not by timing.**
- To stay under ~5.3 A sustained, v4_qx can run at ~265-273 MHz and v4_qc at ~255 MHz.
- The 279.8 / 292.7 / 300 MHz builds can't be used at their full clocks.
- Throughput now scales with energy per cell, not Fmax. ~1,083 GCUPS (v4_qx @ 273.3) is at the power ceiling for
  this design.
- Further gains need less switching per cell-update (e.g. clock-gating idle engines, narrower datapaths, fewer
  toggling registers), not faster logic.

## v4_qx hbp build held at 250 MHz (logs/card_qx_hbp250.log)
- Card run of swg_v4_qx_pe256_nb4_nk4_L256_hbp_clk250: all 4 correctness sets EXACT, **tput 1,005.1 GCUPS EXACT**.
  Guard peak during the run: 56.3 W, 12 V 4.48 A, 57 C. Card parked on vadd afterwards.
- Sustained power: 200 MHz 56.5 W / 4.47 A; 230 MHz 62.7 W / 4.98 A.
  - That is **+5 W over plain v4_qx at the same clock** (51.4 / 57.6 W): the hard-block + impx implementation costs
    power, likely from the impx replication and denser routing.
  - So at the slot limit it would have to run *slower* than plain v4_qx. The timing gain of hbp is unusable on the
    U50 at 16 engines.

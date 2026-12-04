swg_v4_qf: v4_qx + FillLoop pipeline style=frp
- Hypothesis: qx's worst routed path is the FillTask pipeline-enable replica (ap_enable_reg_pp0_iter2_reg_rep__6 ->
  st_ce1/st_ci2 S pins, -0.325 ns). A free-running pipeline has no global enable. From course_work ckp CK_FRP (never built).
- Change: one pragma (FillLoop: pipeline II=1 style=frp).
- csim 146174 CSIM_PASS (46 runs). cosim 146175 COSIM_PASS, OOC 146176, chip 146178.
- OOC 146176: util_hier.rpt identical to qx (95,629 LUT, 359 MHz): HLS did not apply style=frp to the infinite
  hls::task FillLoop. No effect -> dropped; chip 146178 cancelled.

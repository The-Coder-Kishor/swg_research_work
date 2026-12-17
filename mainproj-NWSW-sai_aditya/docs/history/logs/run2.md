[cs2401.02@rce hls_diff2]$ cd ~/src
[cs2401.02@rce src]$ for f in hls_diff/nwdchain_p*_dw4/hls/syn/report/nw_dchain_csynth.rpt hls_diff2/nwd2chain_p*/hls/syn/report/nw_dchain2_csynth.rpt; do echo "##### $f"; sed -n '/== Performance Estimates/,/Available SLR/p' $f | grep -E "ap_clk|\|Total|Instance  " ; done
##### hls_diff/nwdchain_p25_dw4/hls/syn/report/nw_dchain_csynth.rpt
    |ap_clk  |  3.50 ns|  5.457 ns|     0.52 ns|
        |                    Instance                    |               Module               |   min   |   max   |    min   |    max   | min | max |                      Type                      |
|Instance             |        -|     -|     6975|   12619|    -|
|Total                |        0|     0|     8046|   12720|    0|
##### hls_diff/nwdchain_p75_dw4/hls/syn/report/nw_dchain_csynth.rpt
    |ap_clk  |  3.50 ns|  5.457 ns|     0.52 ns|
        |                    Instance                    |               Module               |   min   |   max   |    min   |    max   | min | max |                      Type                      |
|Instance             |        -|     -|    21123|   37508|    -|
|Total                |        0|     0|    23947|   37609|    0|
##### hls_diff2/nwd2chain_p25/hls/syn/report/nw_dchain2_csynth.rpt
    |ap_clk  |  3.50 ns|  5.312 ns|     0.52 ns|
        |                     Instance                    |                Module               |   min   |   max   |    min   |    max   | min | max |                      Type                      |
|Instance             |        -|     -|     6552|   12755|    -|
|Total                |        0|     0|     7447|   12856|    0|
##### hls_diff2/nwd2chain_p50/hls/syn/report/nw_dchain2_csynth.rpt
    |ap_clk  |  3.50 ns|  5.312 ns|     0.52 ns|
        |                     Instance                    |                Module               |   min   |   max   |    min   |    max   | min | max |                      Type                      |
|Instance             |        -|     -|    13306|   25403|    -|
|Total                |        0|     0|    14903|   25504|    0|
##### hls_diff2/nwd2chain_p75/hls/syn/report/nw_dchain2_csynth.rpt
    |ap_clk  |  3.50 ns|  5.312 ns|     0.52 ns|
        |                     Instance                    |                Module               |   min   |   max   |    min   |    max   | min | max |                      Type                      |
|Instance             |        -|     -|    20315|   38151|    -|
|Total                |        0|     0|    22613|   38252|    0|
[cs2401.02@rce src]$ for f in hls_diff/nwdchain_p*_dw4/hls/syn/report/nw_dchain_Pipeline*_csynth.rpt hls_diff2/nwd2chain_p*/hls/syn/report/nw_dchain2_Pipeline*_csynth.rpt; do echo "##### $f"; grep -E "VITIS_LOOP" $f | head -3; done
##### hls_diff/nwdchain_p25_dw4/hls/syn/report/nw_dchain_Pipeline_VITIS_LOOP_38_2_csynth.rpt
== Vitis HLS Report for 'nw_dchain_Pipeline_VITIS_LOOP_38_2'
        |- VITIS_LOOP_38_2  |        ?|        ?|        28|          1|          1|     ?|       yes|
|ap_clk                                                                                 |   in|    1|  ap_ctrl_hs|                                                     nw_dchain_Pipeline_VITIS_LOOP_38_2|  return value|
##### hls_diff/nwdchain_p75_dw4/hls/syn/report/nw_dchain_Pipeline_VITIS_LOOP_38_2_csynth.rpt
== Vitis HLS Report for 'nw_dchain_Pipeline_VITIS_LOOP_38_2'
        |- VITIS_LOOP_38_2  |        ?|        ?|        78|          1|          1|     ?|       yes|
|ap_clk                                                                                  |   in|    1|  ap_ctrl_hs|                                                      nw_dchain_Pipeline_VITIS_LOOP_38_2|  return value|
##### hls_diff2/nwd2chain_p25/hls/syn/report/nw_dchain2_Pipeline_VITIS_LOOP_36_2_csynth.rpt
== Vitis HLS Report for 'nw_dchain2_Pipeline_VITIS_LOOP_36_2'
        |- VITIS_LOOP_36_2  |        ?|        ?|        28|          1|          1|     ?|       yes|
|ap_clk                                                                                 |   in|    1|  ap_ctrl_hs|                                                    nw_dchain2_Pipeline_VITIS_LOOP_36_2|  return value|
##### hls_diff2/nwd2chain_p50/hls/syn/report/nw_dchain2_Pipeline_VITIS_LOOP_36_2_csynth.rpt
== Vitis HLS Report for 'nw_dchain2_Pipeline_VITIS_LOOP_36_2'
        |- VITIS_LOOP_36_2  |        ?|        ?|        53|          1|          1|     ?|       yes|
|ap_clk                                                                                 |   in|    1|  ap_ctrl_hs|                                                    nw_dchain2_Pipeline_VITIS_LOOP_36_2|  return value|
##### hls_diff2/nwd2chain_p75/hls/syn/report/nw_dchain2_Pipeline_VITIS_LOOP_36_2_csynth.rpt
== Vitis HLS Report for 'nw_dchain2_Pipeline_VITIS_LOOP_36_2'
        |- VITIS_LOOP_36_2  |        ?|        ?|        78|          1|          1|     ?|       yes|
|ap_clk                                                                                  |   in|    1|  ap_ctrl_hs|                                                     nw_dchain2_Pipeline_VITIS_LOOP_36_2|  return value|
[cs2401.02@rce src]$ grep -h "mismatch\|CSim done" hls_diff/logs/nwdchain_p25_dw4-*.log hls_diff2/logs/nwd2chain_p25-*.log
nw_dchain P=25 DW=4: 600 pairs, score mismatches 0, direction-bit mismatches 0
INFO: [SIM 211-1] CSim done with 0 errors.
nw_dchain P=25: 600 pairs, score mismatches 0, direction-bit mismatches 0
INFO: [SIM 211-1] CSim done with 0 errors.
[cs2401.02@rce src]$ 
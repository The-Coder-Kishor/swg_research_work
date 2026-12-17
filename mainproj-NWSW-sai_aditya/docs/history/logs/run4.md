[cs2401.02@rce rtl]$ cd "$(dirname "$(find ~ -name run_rtl.sh -not -path '*/.*' | head -1)")" && pwd && ls -d syn_top_p25_a90_* && squeue -u $USER && tail -n 5 logs/nwrtl_top_p25_a90_n256_s8_t3.3-*.log logs/nwrtl_top_p25_a90_n256_s8_t3.0_explore-*.log
/home/cs2401.02/src/rtl
syn_top_p25_a90_n256_s8_t3.0_explore  syn_top_p25_a90_n256_s8_t3.3
             JOBID PARTITION     NAME     USER ST       TIME  NODES NODELIST(REASON)
==> logs/nwrtl_top_p25_a90_n256_s8_t3.3-105524.log <==
INFO: [Timing 38-91] UpdateTimingParams: Speed grade: -2, Temperature grade: E, Delay Type: max.
INFO: [Timing 38-191] Multithreading enabled for timing update using a maximum of 8 CPUs
INFO: [Timing 38-78] ReportTimingParams: -max_paths 20 -nworst 1 -delay_type max -sort_by slack.
# exit
INFO: [Common 17-206] Exiting Vivado at Sun Oct 11 11:48:16 2026...

==> logs/nwrtl_top_p25_a90_n256_s8_t3.0_explore-105525.log <==
INFO: [Timing 38-91] UpdateTimingParams: Speed grade: -2, Temperature grade: E, Delay Type: max.
INFO: [Timing 38-191] Multithreading enabled for timing update using a maximum of 8 CPUs
INFO: [Timing 38-78] ReportTimingParams: -max_paths 20 -nworst 1 -delay_type max -sort_by slack.
# exit
INFO: [Common 17-206] Exiting Vivado at Sun Oct 11 11:48:53 2026...
[cs2401.02@rce rtl]$ for D in syn_top_p25_a90_n256_s8_t3.3 syn_top_p25_a90_n256_s8_t3.0_explore; do echo "=== $D"; grep -A8 "Design Timing Summary" $D/timing_route.rpt | head -14; grep -E "CLB LUTs|CLB Registers|RAMB18|RAMB36" $D/util_route.rpt; cat $D/worst20.rpt; done
=== syn_top_p25_a90_n256_s8_t3.3
| Design Timing Summary
| ---------------------
------------------------------------------------------------------------------------------------

    WNS(ns)      TNS(ns)  TNS Failing Endpoints  TNS Total Endpoints      WHS(ns)      THS(ns)  THS Failing Endpoints  THS Total Endpoints     WPWS(ns)     TPWS(ns)  TPWS Failing Endpoints  TPWS Total Endpoints  
    -------      -------  ---------------------  -------------------      -------      -------  ---------------------  -------------------     --------     --------  ----------------------  --------------------  
      0.035        0.000                      0               668312        0.010        0.000                      0               668312        1.108        0.000                       0                291024  


| CLB LUTs                   | 241930 |     0 |          0 |    871680 | 27.75 |
| CLB Registers              | 250524 |     0 |          0 |   1743360 | 14.37 |
| CLB Registers                              | 250524 |     0 |          0 |   1743360 | 14.37 |
|   RAMB36/FIFO*    |    0 |     0 |          0 |      1344 |  0.00 |
|   RAMB18          | 2250 |     0 |          0 |      2688 | 83.71 |
|     RAMB18E2 only | 2250 |       |            |           |       |
* Note: Each Block RAM Tile only has one FIFO logic available and therefore can accommodate only one FIFO36E2 or one FIFO18E2. However, if a FIFO18E2 occupies a Block RAM Tile, that tile can still accommodate a RAMB18E2
| RAMB18E2 |   2250 |            BLOCKRAM |
| CLB LUTs                   | 126882 | 115048 |  28.86 |  26.63 |
| CLB Registers              | 171447 |  79077 |  19.50 |   9.15 |
|   RAMB36/FIFO              |      0 |      0 |   0.00 |   0.00 |
|   RAMB18                   |   1050 |   1200 |  78.13 |  89.29 |
* Note: Available Control Sets based on CLB Registers / 8
Copyright 1986-2022 Xilinx, Inc. All Rights Reserved. Copyright 2022-2025 Advanced Micro Devices, Inc. All Rights Reserved.
--------------------------------------------------------------------------------------------------------------------------------------------------
| Tool Version      : Vivado v.2025.1 (lin64) Build 6140274 Wed May 21 22:58:25 MDT 2025
| Date              : Sun Oct 11 11:48:16 2026
| Host              : node06.local running 64-bit Rocky Linux release 8.9 (Green Obsidian)
| Command           : report_timing -max_paths 20 -nworst 1 -unique_pins -file worst20.rpt
| Design            : nw_top
| Device            : xcu50-fsvh2104
| Speed File        : -2  PRODUCTION 1.30 05-01-2022
| Design State      : Physopt postRoute
| Temperature Grade : E
--------------------------------------------------------------------------------------------------------------------------------------------------

Timing Report

Slack (MET) :             0.035ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[3]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.243ns  (logic 0.267ns (8.233%)  route 2.976ns (91.767%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.937     3.045    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X130Y252       LUT6 (Prop_A6LUT_SLICEL_I4_O)
                                                      0.124     3.169 r  grp[5].cap/seg[0].r[3]_i_3__4/O
                         net (fo=1, routed)           0.009     3.178    grp[5].cap/seg[0].r[3]_i_3__4_n_0
    SLICE_X130Y252       MUXF7 (Prop_F7MUX_AB_SLICEL_I1_O)
                                                      0.064     3.242 r  grp[5].cap/seg[0].r_reg[3]_i_1__4/O
                         net (fo=1, routed)           0.030     3.272    grp[5].cap/seg[0].r_reg[3]_i_1__4_n_0
    SLICE_X130Y252       FDRE                                         r  grp[5].cap/seg[0].r_reg[3]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[5].cap/clk
    SLICE_X130Y252       FDRE                                         r  grp[5].cap/seg[0].r_reg[3]/C
                         clock pessimism              0.000     3.320    
                         inter-SLR compensation      -0.003     3.317    
                         clock uncertainty           -0.035     3.282    
    SLICE_X130Y252       FDRE (Setup_BFF_SLICEL_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[3]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.272    
  -------------------------------------------------------------------
                         slack                                  0.035    

Slack (MET) :             0.037ns  (required time - arrival time)
  Source:                 grp[11].cap/selr_reg[21]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[11].cap/seg[7].r_reg[37]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.246ns  (logic 0.132ns (4.067%)  route 3.114ns (95.933%))
  Logic Levels:           1  (LUT5=1)
  Clock Path Skew:        -0.007ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.028     0.028    grp[11].cap/clk
    SLICE_X110Y46        FDRE                                         r  grp[11].cap/selr_reg[21]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X110Y46        FDRE (Prop_DFF2_SLICEL_C_Q)
                                                      0.081     0.109 r  grp[11].cap/selr_reg[21]/Q
                         net (fo=64, routed)          3.042     3.151    grp[11].cap/selr[21]
    SLICE_X128Y9         LUT5 (Prop_D6LUT_SLICEM_I2_O)
                                                      0.051     3.202 r  grp[11].cap/seg[7].r[37]_i_1/O
                         net (fo=1, routed)           0.072     3.274    grp[11].cap/seg[7].r[37]_i_1_n_0
    SLICE_X128Y9         FDRE                                         r  grp[11].cap/seg[7].r_reg[37]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[11].cap/clk
    SLICE_X128Y9         FDRE                                         r  grp[11].cap/seg[7].r_reg[37]/C
                         clock pessimism              0.000     3.321    
                         clock uncertainty           -0.035     3.286    
    SLICE_X128Y9         FDRE (Setup_DFF_SLICEM_C_D)
                                                      0.025     3.311    grp[11].cap/seg[7].r_reg[37]
  -------------------------------------------------------------------
                         required time                          3.311    
                         arrival time                          -3.274    
  -------------------------------------------------------------------
                         slack                                  0.037    

Slack (MET) :             0.041ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[22]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.237ns  (logic 0.247ns (7.630%)  route 2.990ns (92.370%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.021ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.933     3.041    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X128Y250       LUT6 (Prop_D6LUT_SLICEM_I4_O)
                                                      0.099     3.140 r  grp[5].cap/seg[0].r[22]_i_2__4/O
                         net (fo=1, routed)           0.025     3.165    grp[5].cap/seg[0].r[22]_i_2__4_n_0
    SLICE_X128Y250       MUXF7 (Prop_F7MUX_CD_SLICEM_I0_O)
                                                      0.069     3.234 r  grp[5].cap/seg[0].r_reg[22]_i_1__4/O
                         net (fo=1, routed)           0.032     3.266    grp[5].cap/seg[0].r_reg[22]_i_1__4_n_0
    SLICE_X128Y250       FDRE                                         r  grp[5].cap/seg[0].r_reg[22]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[5].cap/clk
    SLICE_X128Y250       FDRE                                         r  grp[5].cap/seg[0].r_reg[22]/C
                         clock pessimism              0.000     3.321    
                         inter-SLR compensation      -0.003     3.318    
                         clock uncertainty           -0.035     3.282    
    SLICE_X128Y250       FDRE (Setup_DFF_SLICEM_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[22]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.266    
  -------------------------------------------------------------------
                         slack                                  0.041    

Slack (MET) :             0.048ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[23]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.230ns  (logic 0.193ns (5.975%)  route 3.037ns (94.025%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.996     3.104    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X127Y249       LUT6 (Prop_C6LUT_SLICEL_I4_O)
                                                      0.050     3.154 r  grp[5].cap/seg[0].r[23]_i_3__4/O
                         net (fo=1, routed)           0.010     3.164    grp[5].cap/seg[0].r[23]_i_3__4_n_0
    SLICE_X127Y249       MUXF7 (Prop_F7MUX_CD_SLICEL_I1_O)
                                                      0.064     3.228 r  grp[5].cap/seg[0].r_reg[23]_i_1__4/O
                         net (fo=1, routed)           0.031     3.259    grp[5].cap/seg[0].r_reg[23]_i_1__4_n_0
    SLICE_X127Y249       FDRE                                         r  grp[5].cap/seg[0].r_reg[23]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[5].cap/clk
    SLICE_X127Y249       FDRE                                         r  grp[5].cap/seg[0].r_reg[23]/C
                         clock pessimism              0.000     3.320    
                         inter-SLR compensation      -0.003     3.317    
                         clock uncertainty           -0.035     3.282    
    SLICE_X127Y249       FDRE (Setup_DFF_SLICEL_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[23]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.259    
  -------------------------------------------------------------------
                         slack                                  0.048    

Slack (MET) :             0.048ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[31]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.230ns  (logic 0.198ns (6.130%)  route 3.032ns (93.870%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.021ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.986     3.094    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X128Y248       LUT6 (Prop_H6LUT_SLICEM_I4_O)
                                                      0.053     3.147 r  grp[5].cap/seg[0].r[31]_i_2__4/O
                         net (fo=1, routed)           0.014     3.161    grp[5].cap/seg[0].r[31]_i_2__4_n_0
    SLICE_X128Y248       MUXF7 (Prop_F7MUX_GH_SLICEM_I0_O)
                                                      0.066     3.227 r  grp[5].cap/seg[0].r_reg[31]_i_1__4/O
                         net (fo=1, routed)           0.032     3.259    grp[5].cap/seg[0].r_reg[31]_i_1__4_n_0
    SLICE_X128Y248       FDRE                                         r  grp[5].cap/seg[0].r_reg[31]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[5].cap/clk
    SLICE_X128Y248       FDRE                                         r  grp[5].cap/seg[0].r_reg[31]/C
                         clock pessimism              0.000     3.321    
                         inter-SLR compensation      -0.003     3.318    
                         clock uncertainty           -0.035     3.282    
    SLICE_X128Y248       FDRE (Setup_HFF_SLICEM_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[31]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.259    
  -------------------------------------------------------------------
                         slack                                  0.048    

Slack (MET) :             0.049ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[1]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[9]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.229ns  (logic 0.249ns (7.711%)  route 2.980ns (92.289%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.021ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[1]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF2_SLICEL_C_Q)
                                                      0.081     0.110 r  grp[5].cap/selr_reg[1]/Q
                         net (fo=128, routed)         2.923     3.033    grp[5].cap/selr[1]
    SLR Crossing[0->1]   
    SLICE_X126Y248       LUT6 (Prop_D6LUT_SLICEM_I2_O)
                                                      0.099     3.132 r  grp[5].cap/seg[0].r[9]_i_2__4/O
                         net (fo=1, routed)           0.025     3.157    grp[5].cap/seg[0].r[9]_i_2__4_n_0
    SLICE_X126Y248       MUXF7 (Prop_F7MUX_CD_SLICEM_I0_O)
                                                      0.069     3.226 r  grp[5].cap/seg[0].r_reg[9]_i_1__4/O
                         net (fo=1, routed)           0.032     3.258    grp[5].cap/seg[0].r_reg[9]_i_1__4_n_0
    SLICE_X126Y248       FDRE                                         r  grp[5].cap/seg[0].r_reg[9]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[5].cap/clk
    SLICE_X126Y248       FDRE                                         r  grp[5].cap/seg[0].r_reg[9]/C
                         clock pessimism              0.000     3.321    
                         inter-SLR compensation      -0.003     3.318    
                         clock uncertainty           -0.035     3.282    
    SLICE_X126Y248       FDRE (Setup_DFF_SLICEM_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[9]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.258    
  -------------------------------------------------------------------
                         slack                                  0.049    

Slack (MET) :             0.054ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[2]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.224ns  (logic 0.193ns (5.986%)  route 3.031ns (94.014%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.990     3.098    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X130Y252       LUT6 (Prop_C6LUT_SLICEL_I4_O)
                                                      0.050     3.148 r  grp[5].cap/seg[0].r[2]_i_3__4/O
                         net (fo=1, routed)           0.010     3.158    grp[5].cap/seg[0].r[2]_i_3__4_n_0
    SLICE_X130Y252       MUXF7 (Prop_F7MUX_CD_SLICEL_I1_O)
                                                      0.064     3.222 r  grp[5].cap/seg[0].r_reg[2]_i_1__4/O
                         net (fo=1, routed)           0.031     3.253    grp[5].cap/seg[0].r_reg[2]_i_1__4_n_0
    SLICE_X130Y252       FDRE                                         r  grp[5].cap/seg[0].r_reg[2]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[5].cap/clk
    SLICE_X130Y252       FDRE                                         r  grp[5].cap/seg[0].r_reg[2]/C
                         clock pessimism              0.000     3.320    
                         inter-SLR compensation      -0.003     3.317    
                         clock uncertainty           -0.035     3.282    
    SLICE_X130Y252       FDRE (Setup_DFF_SLICEL_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[2]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.253    
  -------------------------------------------------------------------
                         slack                                  0.054    

Slack (MET) :             0.054ns  (required time - arrival time)
  Source:                 grp[1].go_reg/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[1].cap/cap_reg[11]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.223ns  (logic 0.080ns (2.482%)  route 3.143ns (97.518%))
  Logic Levels:           0  
  Clock Path Skew:        -0.010ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.030     0.030    clk
    SLICE_X76Y255        FDRE                                         r  grp[1].go_reg/C
  -------------------------------------------------------------------    -------------------
    SLICE_X76Y255        FDRE (Prop_DFF2_SLICEM_C_Q)
                                                      0.080     0.110 r  grp[1].go_reg/Q
                         net (fo=17, routed)          3.143     3.253    grp[1].cap/go
    SLR Crossing[1->0]   
    SLICE_X117Y148       FDRE                                         r  grp[1].cap/cap_reg[11]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[1].cap/clk
    SLICE_X117Y148       FDRE                                         r  grp[1].cap/cap_reg[11]/C
                         clock pessimism              0.000     3.320    
                         inter-SLR compensation      -0.003     3.317    
                         clock uncertainty           -0.035     3.282    
    SLICE_X117Y148       FDRE (Setup_EFF_SLICEL_C_D)
                                                      0.025     3.307    grp[1].cap/cap_reg[11]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.253    
  -------------------------------------------------------------------
                         slack                                  0.054    

Slack (MET) :             0.055ns  (required time - arrival time)
  Source:                 grp[0].cap/selr_reg[41]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[0].cap/seg[13].r_reg[54]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.227ns  (logic 0.151ns (4.680%)  route 3.076ns (95.320%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.028     0.028    grp[0].cap/clk
    SLICE_X138Y158       FDRE                                         r  grp[0].cap/selr_reg[41]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X138Y158       FDRE (Prop_CFF_SLICEL_C_Q)
                                                      0.079     0.107 r  grp[0].cap/selr_reg[41]/Q
                         net (fo=64, routed)          3.046     3.153    grp[0].cap/selr[41]
    SLICE_X153Y138       MUXF7 (Prop_F7MUX_AB_SLICEL_S_O)
                                                      0.072     3.225 r  grp[0].cap/seg[13].r_reg[54]_i_1/O
                         net (fo=1, routed)           0.030     3.255    grp[0].cap/seg[13].r_reg[54]_i_1_n_0
    SLICE_X153Y138       FDRE                                         r  grp[0].cap/seg[13].r_reg[54]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[0].cap/clk
    SLICE_X153Y138       FDRE                                         r  grp[0].cap/seg[13].r_reg[54]/C
                         clock pessimism              0.000     3.320    
                         clock uncertainty           -0.035     3.285    
    SLICE_X153Y138       FDRE (Setup_BFF_SLICEL_C_D)
                                                      0.025     3.310    grp[0].cap/seg[13].r_reg[54]
  -------------------------------------------------------------------
                         required time                          3.310    
                         arrival time                          -3.255    
  -------------------------------------------------------------------
                         slack                                  0.055    

Slack (MET) :             0.057ns  (required time - arrival time)
  Source:                 grp[0].cap/selr_reg[41]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[0].cap/seg[13].r_reg[60]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.225ns  (logic 0.156ns (4.836%)  route 3.069ns (95.164%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.007ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.028     0.028    grp[0].cap/clk
    SLICE_X138Y158       FDRE                                         r  grp[0].cap/selr_reg[41]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X138Y158       FDRE (Prop_CFF_SLICEL_C_Q)
                                                      0.079     0.107 r  grp[0].cap/selr_reg[41]/Q
                         net (fo=64, routed)          3.037     3.144    grp[0].cap/selr[41]
    SLICE_X149Y138       MUXF7 (Prop_F7MUX_CD_SLICEM_S_O)
                                                      0.077     3.221 r  grp[0].cap/seg[13].r_reg[60]_i_1/O
                         net (fo=1, routed)           0.032     3.253    grp[0].cap/seg[13].r_reg[60]_i_1_n_0
    SLICE_X149Y138       FDRE                                         r  grp[0].cap/seg[13].r_reg[60]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[0].cap/clk
    SLICE_X149Y138       FDRE                                         r  grp[0].cap/seg[13].r_reg[60]/C
                         clock pessimism              0.000     3.321    
                         clock uncertainty           -0.035     3.286    
    SLICE_X149Y138       FDRE (Setup_DFF_SLICEM_C_D)
                                                      0.025     3.311    grp[0].cap/seg[13].r_reg[60]
  -------------------------------------------------------------------
                         required time                          3.311    
                         arrival time                          -3.253    
  -------------------------------------------------------------------
                         slack                                  0.057    

Slack (MET) :             0.059ns  (required time - arrival time)
  Source:                 grp[4].cap/selr_reg[17]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[4].cap/seg[5].r_reg[49]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.224ns  (logic 0.155ns (4.808%)  route 3.069ns (95.192%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.007ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.028     0.028    grp[4].cap/clk
    SLICE_X120Y120       FDRE                                         r  grp[4].cap/selr_reg[17]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X120Y120       FDRE (Prop_AFF_SLICEL_C_Q)
                                                      0.079     0.107 r  grp[4].cap/selr_reg[17]/Q
                         net (fo=64, routed)          3.038     3.145    grp[4].cap/selr[17]
    SLICE_X77Y36         MUXF7 (Prop_F7MUX_AB_SLICEM_S_O)
                                                      0.076     3.221 r  grp[4].cap/seg[5].r_reg[49]_i_1__3/O
                         net (fo=1, routed)           0.031     3.252    grp[4].cap/seg[5].r_reg[49]_i_1__3_n_0
    SLICE_X77Y36         FDRE                                         r  grp[4].cap/seg[5].r_reg[49]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[4].cap/clk
    SLICE_X77Y36         FDRE                                         r  grp[4].cap/seg[5].r_reg[49]/C
                         clock pessimism              0.000     3.321    
                         clock uncertainty           -0.035     3.286    
    SLICE_X77Y36         FDRE (Setup_BFF_SLICEM_C_D)
                                                      0.025     3.311    grp[4].cap/seg[5].r_reg[49]
  -------------------------------------------------------------------
                         required time                          3.311    
                         arrival time                          -3.252    
  -------------------------------------------------------------------
                         slack                                  0.059    

Slack (MET) :             0.059ns  (required time - arrival time)
  Source:                 grp[0].cap/selr_reg[41]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[0].cap/seg[13].r_reg[62]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.223ns  (logic 0.155ns (4.808%)  route 3.068ns (95.192%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.007ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.028     0.028    grp[0].cap/clk
    SLICE_X138Y158       FDRE                                         r  grp[0].cap/selr_reg[41]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X138Y158       FDRE (Prop_CFF_SLICEL_C_Q)
                                                      0.079     0.107 r  grp[0].cap/selr_reg[41]/Q
                         net (fo=64, routed)          3.037     3.144    grp[0].cap/selr[41]
    SLICE_X149Y138       MUXF7 (Prop_F7MUX_AB_SLICEM_S_O)
                                                      0.076     3.220 r  grp[0].cap/seg[13].r_reg[62]_i_1/O
                         net (fo=1, routed)           0.031     3.251    grp[0].cap/seg[13].r_reg[62]_i_1_n_0
    SLICE_X149Y138       FDRE                                         r  grp[0].cap/seg[13].r_reg[62]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[0].cap/clk
    SLICE_X149Y138       FDRE                                         r  grp[0].cap/seg[13].r_reg[62]/C
                         clock pessimism              0.000     3.321    
                         clock uncertainty           -0.035     3.286    
    SLICE_X149Y138       FDRE (Setup_BFF_SLICEM_C_D)
                                                      0.025     3.311    grp[0].cap/seg[13].r_reg[62]
  -------------------------------------------------------------------
                         required time                          3.311    
                         arrival time                          -3.251    
  -------------------------------------------------------------------
                         slack                                  0.059    

Slack (MET) :             0.060ns  (required time - arrival time)
  Source:                 grp[11].cap/selr_reg[21]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[11].cap/seg[7].r_reg[35]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.221ns  (logic 0.131ns (4.067%)  route 3.090ns (95.933%))
  Logic Levels:           1  (LUT5=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.028     0.028    grp[11].cap/clk
    SLICE_X110Y46        FDRE                                         r  grp[11].cap/selr_reg[21]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X110Y46        FDRE (Prop_DFF2_SLICEL_C_Q)
                                                      0.081     0.109 r  grp[11].cap/selr_reg[21]/Q
                         net (fo=64, routed)          3.040     3.149    grp[11].cap/selr[21]
    SLICE_X127Y7         LUT5 (Prop_C6LUT_SLICEL_I2_O)
                                                      0.050     3.199 r  grp[11].cap/seg[7].r[35]_i_1/O
                         net (fo=1, routed)           0.050     3.249    grp[11].cap/seg[7].r[35]_i_1_n_0
    SLICE_X127Y7         FDRE                                         r  grp[11].cap/seg[7].r_reg[35]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[11].cap/clk
    SLICE_X127Y7         FDRE                                         r  grp[11].cap/seg[7].r_reg[35]/C
                         clock pessimism              0.000     3.320    
                         clock uncertainty           -0.035     3.285    
    SLICE_X127Y7         FDRE (Setup_CFF_SLICEL_C_D)
                                                      0.025     3.310    grp[11].cap/seg[7].r_reg[35]
  -------------------------------------------------------------------
                         required time                          3.310    
                         arrival time                          -3.249    
  -------------------------------------------------------------------
                         slack                                  0.060    

Slack (MET) :             0.061ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[20]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.216ns  (logic 0.290ns (9.017%)  route 2.926ns (90.983%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.887     2.995    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X130Y248       LUT6 (Prop_B6LUT_SLICEL_I4_O)
                                                      0.148     3.143 r  grp[5].cap/seg[0].r[20]_i_2__4/O
                         net (fo=1, routed)           0.009     3.152    grp[5].cap/seg[0].r[20]_i_2__4_n_0
    SLICE_X130Y248       MUXF7 (Prop_F7MUX_AB_SLICEL_I0_O)
                                                      0.063     3.215 r  grp[5].cap/seg[0].r_reg[20]_i_1__4/O
                         net (fo=1, routed)           0.030     3.245    grp[5].cap/seg[0].r_reg[20]_i_1__4_n_0
    SLICE_X130Y248       FDRE                                         r  grp[5].cap/seg[0].r_reg[20]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[5].cap/clk
    SLICE_X130Y248       FDRE                                         r  grp[5].cap/seg[0].r_reg[20]/C
                         clock pessimism              0.000     3.320    
                         inter-SLR compensation      -0.003     3.317    
                         clock uncertainty           -0.035     3.282    
    SLICE_X130Y248       FDRE (Setup_BFF_SLICEL_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[20]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.245    
  -------------------------------------------------------------------
                         slack                                  0.061    

Slack (MET) :             0.062ns  (required time - arrival time)
  Source:                 grp[11].cap/selr_reg[21]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[11].cap/seg[7].r_reg[33]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.219ns  (logic 0.131ns (4.069%)  route 3.088ns (95.931%))
  Logic Levels:           1  (LUT5=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.028     0.028    grp[11].cap/clk
    SLICE_X110Y46        FDRE                                         r  grp[11].cap/selr_reg[21]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X110Y46        FDRE (Prop_DFF2_SLICEL_C_Q)
                                                      0.081     0.109 r  grp[11].cap/selr_reg[21]/Q
                         net (fo=64, routed)          3.039     3.148    grp[11].cap/selr[21]
    SLICE_X127Y7         LUT5 (Prop_D6LUT_SLICEL_I2_O)
                                                      0.050     3.198 r  grp[11].cap/seg[7].r[33]_i_1/O
                         net (fo=1, routed)           0.049     3.247    grp[11].cap/seg[7].r[33]_i_1_n_0
    SLICE_X127Y7         FDRE                                         r  grp[11].cap/seg[7].r_reg[33]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[11].cap/clk
    SLICE_X127Y7         FDRE                                         r  grp[11].cap/seg[7].r_reg[33]/C
                         clock pessimism              0.000     3.320    
                         clock uncertainty           -0.035     3.285    
    SLICE_X127Y7         FDRE (Setup_DFF_SLICEL_C_D)
                                                      0.025     3.310    grp[11].cap/seg[7].r_reg[33]
  -------------------------------------------------------------------
                         required time                          3.310    
                         arrival time                          -3.247    
  -------------------------------------------------------------------
                         slack                                  0.062    

Slack (MET) :             0.062ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[30]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.216ns  (logic 0.235ns (7.307%)  route 2.981ns (92.693%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.021ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.933     3.041    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X128Y249       LUT6 (Prop_B6LUT_SLICEM_I4_O)
                                                      0.089     3.130 r  grp[5].cap/seg[0].r[30]_i_2__4/O
                         net (fo=1, routed)           0.017     3.147    grp[5].cap/seg[0].r[30]_i_2__4_n_0
    SLICE_X128Y249       MUXF7 (Prop_F7MUX_AB_SLICEM_I0_O)
                                                      0.067     3.214 r  grp[5].cap/seg[0].r_reg[30]_i_1__4/O
                         net (fo=1, routed)           0.031     3.245    grp[5].cap/seg[0].r_reg[30]_i_1__4_n_0
    SLICE_X128Y249       FDRE                                         r  grp[5].cap/seg[0].r_reg[30]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[5].cap/clk
    SLICE_X128Y249       FDRE                                         r  grp[5].cap/seg[0].r_reg[30]/C
                         clock pessimism              0.000     3.321    
                         inter-SLR compensation      -0.003     3.318    
                         clock uncertainty           -0.035     3.282    
    SLICE_X128Y249       FDRE (Setup_BFF_SLICEM_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[30]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.245    
  -------------------------------------------------------------------
                         slack                                  0.062    

Slack (MET) :             0.065ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[13]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.213ns  (logic 0.241ns (7.502%)  route 2.972ns (92.498%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.320 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.932     3.040    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X130Y251       LUT6 (Prop_D6LUT_SLICEL_I4_O)
                                                      0.099     3.139 r  grp[5].cap/seg[0].r[13]_i_2__4/O
                         net (fo=1, routed)           0.009     3.148    grp[5].cap/seg[0].r[13]_i_2__4_n_0
    SLICE_X130Y251       MUXF7 (Prop_F7MUX_CD_SLICEL_I0_O)
                                                      0.063     3.211 r  grp[5].cap/seg[0].r_reg[13]_i_1__4/O
                         net (fo=1, routed)           0.031     3.242    grp[5].cap/seg[0].r_reg[13]_i_1__4_n_0
    SLICE_X130Y251       FDRE                                         r  grp[5].cap/seg[0].r_reg[13]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.020     3.320    grp[5].cap/clk
    SLICE_X130Y251       FDRE                                         r  grp[5].cap/seg[0].r_reg[13]/C
                         clock pessimism              0.000     3.320    
                         inter-SLR compensation      -0.003     3.317    
                         clock uncertainty           -0.035     3.282    
    SLICE_X130Y251       FDRE (Setup_DFF_SLICEL_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[13]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.242    
  -------------------------------------------------------------------
                         slack                                  0.065    

Slack (MET) :             0.067ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[17]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.212ns  (logic 0.199ns (6.196%)  route 3.013ns (93.804%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.021ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.956     3.064    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X128Y248       LUT6 (Prop_D6LUT_SLICEM_I4_O)
                                                      0.051     3.115 r  grp[5].cap/seg[0].r[17]_i_2__4/O
                         net (fo=1, routed)           0.025     3.140    grp[5].cap/seg[0].r[17]_i_2__4_n_0
    SLICE_X128Y248       MUXF7 (Prop_F7MUX_CD_SLICEM_I0_O)
                                                      0.069     3.209 r  grp[5].cap/seg[0].r_reg[17]_i_1__4/O
                         net (fo=1, routed)           0.032     3.241    grp[5].cap/seg[0].r_reg[17]_i_1__4_n_0
    SLICE_X128Y248       FDRE                                         r  grp[5].cap/seg[0].r_reg[17]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[5].cap/clk
    SLICE_X128Y248       FDRE                                         r  grp[5].cap/seg[0].r_reg[17]/C
                         clock pessimism              0.000     3.321    
                         inter-SLR compensation      -0.003     3.318    
                         clock uncertainty           -0.035     3.282    
    SLICE_X128Y248       FDRE (Setup_DFF_SLICEM_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[17]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.241    
  -------------------------------------------------------------------
                         slack                                  0.067    

Slack (MET) :             0.071ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[26]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.207ns  (logic 0.183ns (5.706%)  route 3.024ns (94.294%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.021ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.975     3.083    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X129Y252       LUT6 (Prop_G6LUT_SLICEM_I4_O)
                                                      0.037     3.120 r  grp[5].cap/seg[0].r[26]_i_3__4/O
                         net (fo=1, routed)           0.017     3.137    grp[5].cap/seg[0].r[26]_i_3__4_n_0
    SLICE_X129Y252       MUXF7 (Prop_F7MUX_GH_SLICEM_I1_O)
                                                      0.067     3.204 r  grp[5].cap/seg[0].r_reg[26]_i_1__4/O
                         net (fo=1, routed)           0.032     3.236    grp[5].cap/seg[0].r_reg[26]_i_1__4_n_0
    SLICE_X129Y252       FDRE                                         r  grp[5].cap/seg[0].r_reg[26]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[5].cap/clk
    SLICE_X129Y252       FDRE                                         r  grp[5].cap/seg[0].r_reg[26]/C
                         clock pessimism              0.000     3.321    
                         inter-SLR compensation      -0.003     3.318    
                         clock uncertainty           -0.035     3.282    
    SLICE_X129Y252       FDRE (Setup_HFF_SLICEM_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[26]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.236    
  -------------------------------------------------------------------
                         slack                                  0.071    

Slack (MET) :             0.071ns  (required time - arrival time)
  Source:                 grp[5].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Destination:            grp[5].cap/seg[0].r_reg[19]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.650ns period=3.300ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.300ns  (clk rise@3.300ns - clk rise@0.000ns)
  Data Path Delay:        3.207ns  (logic 0.270ns (8.419%)  route 2.937ns (91.581%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.321 - 3.300 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.021ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=291023, unset)       0.029     0.029    grp[5].cap/clk
    SLICE_X123Y136       FDRE                                         r  grp[5].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X123Y136       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[5].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.884     2.992    grp[5].cap/selr[0]
    SLR Crossing[0->1]   
    SLICE_X128Y249       LUT6 (Prop_C6LUT_SLICEM_I4_O)
                                                      0.123     3.115 r  grp[5].cap/seg[0].r[19]_i_3__4/O
                         net (fo=1, routed)           0.021     3.136    grp[5].cap/seg[0].r[19]_i_3__4_n_0
    SLICE_X128Y249       MUXF7 (Prop_F7MUX_CD_SLICEM_I1_O)
                                                      0.068     3.204 r  grp[5].cap/seg[0].r_reg[19]_i_1__4/O
                         net (fo=1, routed)           0.032     3.236    grp[5].cap/seg[0].r_reg[19]_i_1__4_n_0
    SLICE_X128Y249       FDRE                                         r  grp[5].cap/seg[0].r_reg[19]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.300     3.300 r  
                                                      0.000     3.300 r  clk (IN)
                         net (fo=291023, unset)       0.021     3.321    grp[5].cap/clk
    SLICE_X128Y249       FDRE                                         r  grp[5].cap/seg[0].r_reg[19]/C
                         clock pessimism              0.000     3.321    
                         inter-SLR compensation      -0.003     3.318    
                         clock uncertainty           -0.035     3.282    
    SLICE_X128Y249       FDRE (Setup_DFF_SLICEM_C_D)
                                                      0.025     3.307    grp[5].cap/seg[0].r_reg[19]
  -------------------------------------------------------------------
                         required time                          3.307    
                         arrival time                          -3.236    
  -------------------------------------------------------------------
                         slack                                  0.071    




=== syn_top_p25_a90_n256_s8_t3.0_explore
| Design Timing Summary
| ---------------------
------------------------------------------------------------------------------------------------

    WNS(ns)      TNS(ns)  TNS Failing Endpoints  TNS Total Endpoints      WHS(ns)      THS(ns)  THS Failing Endpoints  THS Total Endpoints     WPWS(ns)     TPWS(ns)  TPWS Failing Endpoints  TPWS Total Endpoints  
    -------      -------  ---------------------  -------------------      -------      -------  ---------------------  -------------------     --------     --------  ----------------------  --------------------  
      0.011        0.000                      0               665669        0.010        0.000                      0               665669        0.958        0.000                       0                290631  


| CLB LUTs                   | 242651 |     0 |          0 |    871680 | 27.84 |
| CLB Registers              | 250131 |     0 |          0 |   1743360 | 14.35 |
| CLB Registers                              | 250131 |     0 |          0 |   1743360 | 14.35 |
|   RAMB36/FIFO*    |    0 |     0 |          0 |      1344 |  0.00 |
|   RAMB18          | 2250 |     0 |          0 |      2688 | 83.71 |
|     RAMB18E2 only | 2250 |       |            |           |       |
* Note: Each Block RAM Tile only has one FIFO logic available and therefore can accommodate only one FIFO36E2 or one FIFO18E2. However, if a FIFO18E2 occupies a Block RAM Tile, that tile can still accommodate a RAMB18E2
| RAMB18E2 |   2250 |            BLOCKRAM |
| CLB LUTs                   | 115403 | 127248 |  26.25 |  29.46 |
| CLB Registers              |  78792 | 171339 |   8.96 |  19.83 |
|   RAMB36/FIFO              |      0 |      0 |   0.00 |   0.00 |
|   RAMB18                   |   1200 |   1050 |  89.29 |  78.13 |
* Note: Available Control Sets based on CLB Registers / 8
Copyright 1986-2022 Xilinx, Inc. All Rights Reserved. Copyright 2022-2025 Advanced Micro Devices, Inc. All Rights Reserved.
--------------------------------------------------------------------------------------------------------------------------------------------------
| Tool Version      : Vivado v.2025.1 (lin64) Build 6140274 Wed May 21 22:58:25 MDT 2025
| Date              : Sun Oct 11 11:48:53 2026
| Host              : node06.local running 64-bit Rocky Linux release 8.9 (Green Obsidian)
| Command           : report_timing -max_paths 20 -nworst 1 -unique_pins -file worst20.rpt
| Design            : nw_top
| Device            : xcu50-fsvh2104
| Speed File        : -2  PRODUCTION 1.30 05-01-2022
| Design State      : Physopt postRoute
| Temperature Grade : E
--------------------------------------------------------------------------------------------------------------------------------------------------

Timing Report

Slack (MET) :             0.011ns  (required time - arrival time)
  Source:                 units[39].u/en_rep_reg[7]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            units[39].u/seg[7].r_reg[33]/CE
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.884ns  (logic 0.078ns (2.704%)  route 2.806ns (97.296%))
  Logic Levels:           0  
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    units[39].u/clk
    SLICE_X97Y306        FDRE                                         r  units[39].u/en_rep_reg[7]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X97Y306        FDRE (Prop_HFF2_SLICEM_C_Q)
                                                      0.078     0.108 r  units[39].u/en_rep_reg[7]/Q
                         net (fo=64, routed)          2.806     2.914    units[39].u/en_rep[7]
    SLICE_X118Y376       FDRE                                         r  units[39].u/seg[7].r_reg[33]/CE
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    units[39].u/clk
    SLICE_X118Y376       FDRE                                         r  units[39].u/seg[7].r_reg[33]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X118Y376       FDRE (Setup_DFF2_SLICEM_C_CE)
                                                     -0.060     2.926    units[39].u/seg[7].r_reg[33]
  -------------------------------------------------------------------
                         required time                          2.926    
                         arrival time                          -2.914    
  -------------------------------------------------------------------
                         slack                                  0.011    

Slack (MET) :             0.011ns  (required time - arrival time)
  Source:                 units[39].u/en_rep_reg[7]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            units[39].u/seg[7].r_reg[35]/CE
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.884ns  (logic 0.078ns (2.704%)  route 2.806ns (97.296%))
  Logic Levels:           0  
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    units[39].u/clk
    SLICE_X97Y306        FDRE                                         r  units[39].u/en_rep_reg[7]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X97Y306        FDRE (Prop_HFF2_SLICEM_C_Q)
                                                      0.078     0.108 r  units[39].u/en_rep_reg[7]/Q
                         net (fo=64, routed)          2.806     2.914    units[39].u/en_rep[7]
    SLICE_X118Y376       FDRE                                         r  units[39].u/seg[7].r_reg[35]/CE
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    units[39].u/clk
    SLICE_X118Y376       FDRE                                         r  units[39].u/seg[7].r_reg[35]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X118Y376       FDRE (Setup_CFF2_SLICEM_C_CE)
                                                     -0.060     2.926    units[39].u/seg[7].r_reg[35]
  -------------------------------------------------------------------
                         required time                          2.926    
                         arrival time                          -2.914    
  -------------------------------------------------------------------
                         slack                                  0.011    

Slack (MET) :             0.011ns  (required time - arrival time)
  Source:                 units[39].u/en_rep_reg[7]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            units[39].u/seg[7].r_reg[37]/CE
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.884ns  (logic 0.078ns (2.704%)  route 2.806ns (97.296%))
  Logic Levels:           0  
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    units[39].u/clk
    SLICE_X97Y306        FDRE                                         r  units[39].u/en_rep_reg[7]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X97Y306        FDRE (Prop_HFF2_SLICEM_C_Q)
                                                      0.078     0.108 r  units[39].u/en_rep_reg[7]/Q
                         net (fo=64, routed)          2.806     2.914    units[39].u/en_rep[7]
    SLICE_X118Y376       FDRE                                         r  units[39].u/seg[7].r_reg[37]/CE
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    units[39].u/clk
    SLICE_X118Y376       FDRE                                         r  units[39].u/seg[7].r_reg[37]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X118Y376       FDRE (Setup_BFF2_SLICEM_C_CE)
                                                     -0.060     2.926    units[39].u/seg[7].r_reg[37]
  -------------------------------------------------------------------
                         required time                          2.926    
                         arrival time                          -2.914    
  -------------------------------------------------------------------
                         slack                                  0.011    

Slack (MET) :             0.011ns  (required time - arrival time)
  Source:                 units[39].u/en_rep_reg[7]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            units[39].u/seg[7].r_reg[39]/CE
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.884ns  (logic 0.078ns (2.704%)  route 2.806ns (97.296%))
  Logic Levels:           0  
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    units[39].u/clk
    SLICE_X97Y306        FDRE                                         r  units[39].u/en_rep_reg[7]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X97Y306        FDRE (Prop_HFF2_SLICEM_C_Q)
                                                      0.078     0.108 r  units[39].u/en_rep_reg[7]/Q
                         net (fo=64, routed)          2.806     2.914    units[39].u/en_rep[7]
    SLICE_X118Y376       FDRE                                         r  units[39].u/seg[7].r_reg[39]/CE
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    units[39].u/clk
    SLICE_X118Y376       FDRE                                         r  units[39].u/seg[7].r_reg[39]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X118Y376       FDRE (Setup_AFF2_SLICEM_C_CE)
                                                     -0.060     2.926    units[39].u/seg[7].r_reg[39]
  -------------------------------------------------------------------
                         required time                          2.926    
                         arrival time                          -2.914    
  -------------------------------------------------------------------
                         slack                                  0.011    

Slack (MET) :             0.013ns  (required time - arrival time)
  Source:                 grp[4].cap/selr_reg[2]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[4].cap/seg[0].r_reg[23]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.966ns  (logic 0.150ns (5.058%)  route 2.816ns (94.942%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.028     0.028    grp[4].cap/clk
    SLICE_X117Y258       FDRE                                         r  grp[4].cap/selr_reg[2]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X117Y258       FDRE (Prop_CFF2_SLICEL_C_Q)
                                                      0.080     0.108 r  grp[4].cap/selr_reg[2]/Q
                         net (fo=64, routed)          2.785     2.893    grp[4].cap/selr[2]
    SLR Crossing[1->0]   
    SLICE_X98Y194        MUXF7 (Prop_F7MUX_GH_SLICEL_S_O)
                                                      0.070     2.963 r  grp[4].cap/seg[0].r_reg[23]_i_1__3/O
                         net (fo=1, routed)           0.031     2.994    grp[4].cap/seg[0].r_reg[23]_i_1__3_n_0
    SLICE_X98Y194        FDRE                                         r  grp[4].cap/seg[0].r_reg[23]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    grp[4].cap/clk
    SLICE_X98Y194        FDRE                                         r  grp[4].cap/seg[0].r_reg[23]/C
                         clock pessimism              0.000     3.020    
                         inter-SLR compensation      -0.003     3.017    
                         clock uncertainty           -0.035     2.982    
    SLICE_X98Y194        FDRE (Setup_HFF_SLICEL_C_D)
                                                      0.025     3.007    grp[4].cap/seg[0].r_reg[23]
  -------------------------------------------------------------------
                         required time                          3.007    
                         arrival time                          -2.994    
  -------------------------------------------------------------------
                         slack                                  0.013    

Slack (MET) :             0.014ns  (required time - arrival time)
  Source:                 grp[7].sel_reg[1]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[7].cap/selr_reg[16]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.968ns  (logic 0.081ns (2.729%)  route 2.887ns (97.271%))
  Logic Levels:           0  
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.029     0.029    clk
    SLICE_X64Y299        FDRE                                         r  grp[7].sel_reg[1]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X64Y299        FDRE (Prop_GFF2_SLICEL_C_Q)
                                                      0.081     0.110 r  grp[7].sel_reg[1]/Q
                         net (fo=24, routed)          2.887     2.997    grp[7].cap/Q[1]
    SLICE_X145Y333       FDRE                                         r  grp[7].cap/selr_reg[16]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    grp[7].cap/clk
    SLICE_X145Y333       FDRE                                         r  grp[7].cap/selr_reg[16]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X145Y333       FDRE (Setup_GFF2_SLICEM_C_D)
                                                      0.025     3.011    grp[7].cap/selr_reg[16]
  -------------------------------------------------------------------
                         required time                          3.011    
                         arrival time                          -2.997    
  -------------------------------------------------------------------
                         slack                                  0.014    

Slack (MET) :             0.018ns  (required time - arrival time)
  Source:                 units[44].u/arr/op_valid_reg/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            units[44].u/en_rep_reg[6]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.959ns  (logic 0.076ns (2.568%)  route 2.883ns (97.432%))
  Logic Levels:           0  
  Clock Path Skew:        -0.010ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    units[44].u/arr/clk
    SLICE_X76Y237        FDRE                                         r  units[44].u/arr/op_valid_reg/C
  -------------------------------------------------------------------    -------------------
    SLICE_X76Y237        FDRE (Prop_EFF_SLICEM_C_Q)
                                                      0.076     0.106 r  units[44].u/arr/op_valid_reg/Q
                         net (fo=15, routed)          2.883     2.989    units[44].u/a_op_valid
    SLR Crossing[0->1]   
    SLICE_X117Y325       FDRE                                         r  units[44].u/en_rep_reg[6]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    units[44].u/clk
    SLICE_X117Y325       FDRE                                         r  units[44].u/en_rep_reg[6]/C
                         clock pessimism              0.000     3.020    
                         inter-SLR compensation      -0.003     3.017    
                         clock uncertainty           -0.035     2.982    
    SLICE_X117Y325       FDRE (Setup_EFF2_SLICEL_C_D)
                                                      0.025     3.007    units[44].u/en_rep_reg[6]
  -------------------------------------------------------------------
                         required time                          3.007    
                         arrival time                          -2.989    
  -------------------------------------------------------------------
                         slack                                  0.018    

Slack (MET) :             0.021ns  (required time - arrival time)
  Source:                 grp[4].cap/selr_reg[2]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[4].cap/seg[0].r_reg[10]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.958ns  (logic 0.157ns (5.307%)  route 2.801ns (94.693%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.007ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.021ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.028     0.028    grp[4].cap/clk
    SLICE_X117Y258       FDRE                                         r  grp[4].cap/selr_reg[2]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X117Y258       FDRE (Prop_CFF2_SLICEL_C_Q)
                                                      0.080     0.108 r  grp[4].cap/selr_reg[2]/Q
                         net (fo=64, routed)          2.769     2.877    grp[4].cap/selr[2]
    SLR Crossing[1->0]   
    SLICE_X99Y202        MUXF7 (Prop_F7MUX_CD_SLICEM_S_O)
                                                      0.077     2.954 r  grp[4].cap/seg[0].r_reg[10]_i_1__3/O
                         net (fo=1, routed)           0.032     2.986    grp[4].cap/seg[0].r_reg[10]_i_1__3_n_0
    SLICE_X99Y202        FDRE                                         r  grp[4].cap/seg[0].r_reg[10]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    grp[4].cap/clk
    SLICE_X99Y202        FDRE                                         r  grp[4].cap/seg[0].r_reg[10]/C
                         clock pessimism              0.000     3.021    
                         inter-SLR compensation      -0.003     3.018    
                         clock uncertainty           -0.035     2.982    
    SLICE_X99Y202        FDRE (Setup_DFF_SLICEM_C_D)
                                                      0.025     3.007    grp[4].cap/seg[0].r_reg[10]
  -------------------------------------------------------------------
                         required time                          3.007    
                         arrival time                          -2.986    
  -------------------------------------------------------------------
                         slack                                  0.021    

Slack (MET) :             0.024ns  (required time - arrival time)
  Source:                 cap2/selr_reg[38]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            cap2/seg[9].r_reg[5]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.957ns  (logic 0.225ns (7.609%)  route 2.732ns (92.391%))
  Logic Levels:           1  (LUT5=1)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.029     0.029    cap2/clk
    SLICE_X110Y369       FDRE                                         r  cap2/selr_reg[38]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X110Y369       FDRE (Prop_HFF_SLICEL_C_Q)
                                                      0.079     0.108 r  cap2/selr_reg[38]/Q
                         net (fo=64, routed)          2.683     2.791    cap2/selr[38]
    SLICE_X101Y403       LUT5 (Prop_D6LUT_SLICEL_I3_O)
                                                      0.146     2.937 r  cap2/seg[9].r[5]_i_1/O
                         net (fo=1, routed)           0.049     2.986    cap2/seg[9].r[5]_i_1_n_0
    SLICE_X101Y403       FDRE                                         r  cap2/seg[9].r_reg[5]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    cap2/clk
    SLICE_X101Y403       FDRE                                         r  cap2/seg[9].r_reg[5]/C
                         clock pessimism              0.000     3.020    
                         clock uncertainty           -0.035     2.985    
    SLICE_X101Y403       FDRE (Setup_DFF_SLICEL_C_D)
                                                      0.025     3.010    cap2/seg[9].r_reg[5]
  -------------------------------------------------------------------
                         required time                          3.010    
                         arrival time                          -2.986    
  -------------------------------------------------------------------
                         slack                                  0.024    

Slack (MET) :             0.026ns  (required time - arrival time)
  Source:                 grp[4].cap/selr_reg[2]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[4].cap/seg[0].r_reg[11]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.953ns  (logic 0.150ns (5.080%)  route 2.803ns (94.920%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns
  Inter-SLR Compensation: 0.003ns  (DCD * PF)
    Destination Clock Delay (DCD):    0.020ns
    Prorating Factor         (PF):    0.150

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.028     0.028    grp[4].cap/clk
    SLICE_X117Y258       FDRE                                         r  grp[4].cap/selr_reg[2]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X117Y258       FDRE (Prop_CFF2_SLICEL_C_Q)
                                                      0.080     0.108 r  grp[4].cap/selr_reg[2]/Q
                         net (fo=64, routed)          2.772     2.880    grp[4].cap/selr[2]
    SLR Crossing[1->0]   
    SLICE_X83Y203        MUXF7 (Prop_F7MUX_CD_SLICEL_S_O)
                                                      0.070     2.950 r  grp[4].cap/seg[0].r_reg[11]_i_1__3/O
                         net (fo=1, routed)           0.031     2.981    grp[4].cap/seg[0].r_reg[11]_i_1__3_n_0
    SLICE_X83Y203        FDRE                                         r  grp[4].cap/seg[0].r_reg[11]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    grp[4].cap/clk
    SLICE_X83Y203        FDRE                                         r  grp[4].cap/seg[0].r_reg[11]/C
                         clock pessimism              0.000     3.020    
                         inter-SLR compensation      -0.003     3.017    
                         clock uncertainty           -0.035     2.982    
    SLICE_X83Y203        FDRE (Setup_DFF_SLICEL_C_D)
                                                      0.025     3.007    grp[4].cap/seg[0].r_reg[11]
  -------------------------------------------------------------------
                         required time                          3.007    
                         arrival time                          -2.981    
  -------------------------------------------------------------------
                         slack                                  0.026    

Slack (MET) :             0.033ns  (required time - arrival time)
  Source:                 grp[7].sel_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[7].cap/selr_reg[18]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.948ns  (logic 0.080ns (2.713%)  route 2.868ns (97.287%))
  Logic Levels:           0  
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.029     0.029    clk
    SLICE_X64Y299        FDRE                                         r  grp[7].sel_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X64Y299        FDRE (Prop_HFF2_SLICEL_C_Q)
                                                      0.080     0.109 r  grp[7].sel_reg[0]/Q
                         net (fo=24, routed)          2.868     2.977    grp[7].cap/Q[0]
    SLICE_X142Y342       FDRE                                         r  grp[7].cap/selr_reg[18]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    grp[7].cap/clk
    SLICE_X142Y342       FDRE                                         r  grp[7].cap/selr_reg[18]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X142Y342       FDRE (Setup_HFF2_SLICEM_C_D)
                                                      0.025     3.011    grp[7].cap/selr_reg[18]
  -------------------------------------------------------------------
                         required time                          3.011    
                         arrival time                          -2.977    
  -------------------------------------------------------------------
                         slack                                  0.033    

Slack (MET) :             0.034ns  (required time - arrival time)
  Source:                 units[55].u/arr/op_valid_reg/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            units[55].u/en_rep_reg[4]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.948ns  (logic 0.079ns (2.679%)  route 2.869ns (97.321%))
  Logic Levels:           0  
  Clock Path Skew:        -0.007ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.028     0.028    units[55].u/arr/clk
    SLICE_X38Y284        FDRE                                         r  units[55].u/arr/op_valid_reg/C
  -------------------------------------------------------------------    -------------------
    SLICE_X38Y284        FDRE (Prop_AFF_SLICEL_C_Q)
                                                      0.079     0.107 r  units[55].u/arr/op_valid_reg/Q
                         net (fo=15, routed)          2.869     2.976    units[55].u/a_op_valid
    SLICE_X141Y317       FDRE                                         r  units[55].u/en_rep_reg[4]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    units[55].u/clk
    SLICE_X141Y317       FDRE                                         r  units[55].u/en_rep_reg[4]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X141Y317       FDRE (Setup_EFF_SLICEM_C_D)
                                                      0.025     3.011    units[55].u/en_rep_reg[4]
  -------------------------------------------------------------------
                         required time                          3.011    
                         arrival time                          -2.976    
  -------------------------------------------------------------------
                         slack                                  0.034    

Slack (MET) :             0.035ns  (required time - arrival time)
  Source:                 grp[4].cap/selr_reg[8]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[4].cap/seg[2].r_reg[63]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.945ns  (logic 0.151ns (5.127%)  route 2.794ns (94.873%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.010ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    grp[4].cap/clk
    SLICE_X129Y280       FDRE                                         r  grp[4].cap/selr_reg[8]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X129Y280       FDRE (Prop_HFF_SLICEM_C_Q)
                                                      0.079     0.109 r  grp[4].cap/selr_reg[8]/Q
                         net (fo=64, routed)          2.764     2.873    grp[4].cap/selr[8]
    SLICE_X153Y304       MUXF7 (Prop_F7MUX_EF_SLICEL_S_O)
                                                      0.072     2.945 r  grp[4].cap/seg[2].r_reg[63]_i_1__3/O
                         net (fo=1, routed)           0.030     2.975    grp[4].cap/seg[2].r_reg[63]_i_1__3_n_0
    SLICE_X153Y304       FDRE                                         r  grp[4].cap/seg[2].r_reg[63]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    grp[4].cap/clk
    SLICE_X153Y304       FDRE                                         r  grp[4].cap/seg[2].r_reg[63]/C
                         clock pessimism              0.000     3.020    
                         clock uncertainty           -0.035     2.985    
    SLICE_X153Y304       FDRE (Setup_FFF_SLICEL_C_D)
                                                      0.025     3.010    grp[4].cap/seg[2].r_reg[63]
  -------------------------------------------------------------------
                         required time                          3.010    
                         arrival time                          -2.975    
  -------------------------------------------------------------------
                         slack                                  0.035    

Slack (MET) :             0.036ns  (required time - arrival time)
  Source:                 grp[8].cap/cap_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[8].cap/seg[0].r_reg[59]/CE
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.859ns  (logic 0.078ns (2.728%)  route 2.781ns (97.272%))
  Logic Levels:           0  
  Clock Path Skew:        -0.010ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    grp[8].cap/clk
    SLICE_X126Y407       FDRE                                         r  grp[8].cap/cap_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X126Y407       FDRE (Prop_HFF2_SLICEM_C_Q)
                                                      0.078     0.108 r  grp[8].cap/cap_reg[0]/Q
                         net (fo=64, routed)          2.781     2.889    grp[8].cap/cap[0]
    SLICE_X147Y244       FDRE                                         r  grp[8].cap/seg[0].r_reg[59]/CE
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    grp[8].cap/clk
    SLICE_X147Y244       FDRE                                         r  grp[8].cap/seg[0].r_reg[59]/C
                         clock pessimism              0.000     3.020    
                         clock uncertainty           -0.035     2.985    
    SLICE_X147Y244       FDRE (Setup_HFF_SLICEL_C_CE)
                                                     -0.060     2.925    grp[8].cap/seg[0].r_reg[59]
  -------------------------------------------------------------------
                         required time                          2.925    
                         arrival time                          -2.889    
  -------------------------------------------------------------------
                         slack                                  0.036    

Slack (MET) :             0.036ns  (required time - arrival time)
  Source:                 grp[2].cap/selr_reg[21]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[2].cap/seg[7].r_reg[43]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.944ns  (logic 0.245ns (8.321%)  route 2.699ns (91.679%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    grp[2].cap/clk
    SLICE_X141Y339       FDRE                                         r  grp[2].cap/selr_reg[21]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X141Y339       FDRE (Prop_CFF_SLICEM_C_Q)
                                                      0.078     0.108 r  grp[2].cap/selr_reg[21]/Q
                         net (fo=128, routed)         2.651     2.759    grp[2].cap/selr[21]
    SLICE_X142Y382       LUT6 (Prop_B6LUT_SLICEM_I4_O)
                                                      0.100     2.859 r  grp[2].cap/seg[7].r[43]_i_2__1/O
                         net (fo=1, routed)           0.017     2.876    grp[2].cap/seg[7].r[43]_i_2__1_n_0
    SLICE_X142Y382       MUXF7 (Prop_F7MUX_AB_SLICEM_I0_O)
                                                      0.067     2.943 r  grp[2].cap/seg[7].r_reg[43]_i_1__1/O
                         net (fo=1, routed)           0.031     2.974    grp[2].cap/seg[7].r_reg[43]_i_1__1_n_0
    SLICE_X142Y382       FDRE                                         r  grp[2].cap/seg[7].r_reg[43]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    grp[2].cap/clk
    SLICE_X142Y382       FDRE                                         r  grp[2].cap/seg[7].r_reg[43]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X142Y382       FDRE (Setup_BFF_SLICEM_C_D)
                                                      0.025     3.011    grp[2].cap/seg[7].r_reg[43]
  -------------------------------------------------------------------
                         required time                          3.011    
                         arrival time                          -2.974    
  -------------------------------------------------------------------
                         slack                                  0.036    

Slack (MET) :             0.038ns  (required time - arrival time)
  Source:                 grp[4].cap/selr_reg[8]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[4].cap/seg[2].r_reg[55]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.942ns  (logic 0.149ns (5.064%)  route 2.793ns (94.936%))
  Logic Levels:           1  (MUXF7=1)
  Clock Path Skew:        -0.010ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    grp[4].cap/clk
    SLICE_X129Y280       FDRE                                         r  grp[4].cap/selr_reg[8]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X129Y280       FDRE (Prop_HFF_SLICEM_C_Q)
                                                      0.079     0.109 r  grp[4].cap/selr_reg[8]/Q
                         net (fo=64, routed)          2.762     2.871    grp[4].cap/selr[8]
    SLICE_X153Y302       MUXF7 (Prop_F7MUX_GH_SLICEL_S_O)
                                                      0.070     2.941 r  grp[4].cap/seg[2].r_reg[55]_i_1__3/O
                         net (fo=1, routed)           0.031     2.972    grp[4].cap/seg[2].r_reg[55]_i_1__3_n_0
    SLICE_X153Y302       FDRE                                         r  grp[4].cap/seg[2].r_reg[55]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    grp[4].cap/clk
    SLICE_X153Y302       FDRE                                         r  grp[4].cap/seg[2].r_reg[55]/C
                         clock pessimism              0.000     3.020    
                         clock uncertainty           -0.035     2.985    
    SLICE_X153Y302       FDRE (Setup_HFF_SLICEL_C_D)
                                                      0.025     3.010    grp[4].cap/seg[2].r_reg[55]
  -------------------------------------------------------------------
                         required time                          3.010    
                         arrival time                          -2.972    
  -------------------------------------------------------------------
                         slack                                  0.038    

Slack (MET) :             0.039ns  (required time - arrival time)
  Source:                 grp[8].cap/selr_reg[0]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[8].cap/seg[0].r_reg[47]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.942ns  (logic 0.264ns (8.974%)  route 2.678ns (91.026%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.029ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.029     0.029    grp[8].cap/clk
    SLICE_X116Y347       FDRE                                         r  grp[8].cap/selr_reg[0]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X116Y347       FDRE (Prop_EFF_SLICEL_C_Q)
                                                      0.079     0.108 r  grp[8].cap/selr_reg[0]/Q
                         net (fo=128, routed)         2.638     2.746    grp[8].cap/selr[0]
    SLICE_X143Y247       LUT6 (Prop_D6LUT_SLICEL_I4_O)
                                                      0.122     2.868 r  grp[8].cap/seg[0].r[47]_i_2__7/O
                         net (fo=1, routed)           0.009     2.877    grp[8].cap/seg[0].r[47]_i_2__7_n_0
    SLICE_X143Y247       MUXF7 (Prop_F7MUX_CD_SLICEL_I0_O)
                                                      0.063     2.940 r  grp[8].cap/seg[0].r_reg[47]_i_1__7/O
                         net (fo=1, routed)           0.031     2.971    grp[8].cap/seg[0].r_reg[47]_i_1__7_n_0
    SLICE_X143Y247       FDRE                                         r  grp[8].cap/seg[0].r_reg[47]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    grp[8].cap/clk
    SLICE_X143Y247       FDRE                                         r  grp[8].cap/seg[0].r_reg[47]/C
                         clock pessimism              0.000     3.020    
                         clock uncertainty           -0.035     2.985    
    SLICE_X143Y247       FDRE (Setup_DFF_SLICEL_C_D)
                                                      0.025     3.010    grp[8].cap/seg[0].r_reg[47]
  -------------------------------------------------------------------
                         required time                          3.010    
                         arrival time                          -2.971    
  -------------------------------------------------------------------
                         slack                                  0.039    

Slack (MET) :             0.043ns  (required time - arrival time)
  Source:                 grp[4].cap/selr_reg[43]/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            grp[4].cap/seg[14].r_reg[63]/D
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.939ns  (logic 0.232ns (7.895%)  route 2.707ns (92.105%))
  Logic Levels:           2  (LUT6=1 MUXF7=1)
  Clock Path Skew:        -0.008ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.020ns = ( 3.020 - 3.000 ) 
    Source Clock Delay      (SCD):    0.028ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.028     0.028    grp[4].cap/clk
    SLICE_X103Y291       FDRE                                         r  grp[4].cap/selr_reg[43]/C
  -------------------------------------------------------------------    -------------------
    SLICE_X103Y291       FDRE (Prop_CFF2_SLICEL_C_Q)
                                                      0.080     0.108 r  grp[4].cap/selr_reg[43]/Q
                         net (fo=128, routed)         2.666     2.774    grp[4].cap/selr[43]
    SLICE_X83Y282        LUT6 (Prop_C6LUT_SLICEL_I2_O)
                                                      0.088     2.862 r  grp[4].cap/seg[14].r[63]_i_3__3/O
                         net (fo=1, routed)           0.010     2.872    grp[4].cap/seg[14].r[63]_i_3__3_n_0
    SLICE_X83Y282        MUXF7 (Prop_F7MUX_CD_SLICEL_I1_O)
                                                      0.064     2.936 r  grp[4].cap/seg[14].r_reg[63]_i_1__3/O
                         net (fo=1, routed)           0.031     2.967    grp[4].cap/seg[14].r_reg[63]_i_1__3_n_0
    SLICE_X83Y282        FDRE                                         r  grp[4].cap/seg[14].r_reg[63]/D
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.020     3.020    grp[4].cap/clk
    SLICE_X83Y282        FDRE                                         r  grp[4].cap/seg[14].r_reg[63]/C
                         clock pessimism              0.000     3.020    
                         clock uncertainty           -0.035     2.985    
    SLICE_X83Y282        FDRE (Setup_DFF_SLICEL_C_D)
                                                      0.025     3.010    grp[4].cap/seg[14].r_reg[63]
  -------------------------------------------------------------------
                         required time                          3.010    
                         arrival time                          -2.967    
  -------------------------------------------------------------------
                         slack                                  0.043    

Slack (MET) :             0.044ns  (required time - arrival time)
  Source:                 units[44].u/arr/chain/g[8].next_pe.pe/fs_o_reg/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[0]/R
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.838ns  (logic 0.602ns (21.215%)  route 2.236ns (78.785%))
  Logic Levels:           6  (LUT3=1 LUT5=1 LUT6=4)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    units[44].u/arr/chain/g[8].next_pe.pe/clk
    SLICE_X11Y200        FDRE                                         r  units[44].u/arr/chain/g[8].next_pe.pe/fs_o_reg/C
  -------------------------------------------------------------------    -------------------
    SLICE_X11Y200        FDRE (Prop_EFF_SLICEM_C_Q)
                                                      0.076     0.106 r  units[44].u/arr/chain/g[8].next_pe.pe/fs_o_reg/Q
                         net (fo=62, routed)          0.565     0.671    units[44].u/arr/chain/g[8].next_pe.pe/fs_o_reg_0
    SLICE_X14Y200        LUT3 (Prop_C6LUT_SLICEL_I1_O)
                                                      0.123     0.794 r  units[44].u/arr/chain/g[8].next_pe.pe/qact[0]_i_1__1108/O
                         net (fo=2, routed)           0.153     0.946    units[44].u/arr/chain/g[8].next_pe.pe/qry_reg[19]_0[0]
    SLICE_X14Y200        LUT6 (Prop_H6LUT_SLICEL_I4_O)
                                                      0.090     1.036 f  units[44].u/arr/chain/g[8].next_pe.pe/ureg[3]_i_7__1063/O
                         net (fo=3, routed)           0.417     1.453    units[44].u/arr/chain/g[9].next_pe.pe/v_o[1]_i_2__1063_0
    SLICE_X11Y200        LUT5 (Prop_B6LUT_SLICEM_I4_O)
                                                      0.089     1.542 r  units[44].u/arr/chain/g[9].next_pe.pe/ureg[3]_i_5__1063/O
                         net (fo=3, routed)           0.399     1.941    units[44].u/arr/chain/g[8].next_pe.pe/ureg_reg[3]_1
    SLICE_X12Y199        LUT6 (Prop_H6LUT_SLICEL_I2_O)
                                                      0.099     2.040 r  units[44].u/arr/chain/g[8].next_pe.pe/v_o[1]_i_2__1063/O
                         net (fo=3, routed)           0.385     2.425    units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[1]_1
    SLICE_X11Y199        LUT6 (Prop_B6LUT_SLICEM_I3_O)
                                                      0.037     2.462 f  units[44].u/arr/chain/g[9].next_pe.pe/xreg[1]_i_2__1108/O
                         net (fo=1, routed)           0.096     2.558    units[44].u/arr/chain/g[8].next_pe.pe/xreg_reg[1]_2
    SLICE_X11Y199        LUT6 (Prop_C6LUT_SLICEM_I0_O)
                                                      0.088     2.646 r  units[44].u/arr/chain/g[8].next_pe.pe/xreg[1]_i_1__1108/O
                         net (fo=2, routed)           0.222     2.868    units[44].u/arr/chain/g[9].next_pe.pe/SR[0]
    SLICE_X11Y200        FDRE                                         r  units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[0]/R
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    units[44].u/arr/chain/g[9].next_pe.pe/clk
    SLICE_X11Y200        FDRE                                         r  units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[0]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X11Y200        FDRE (Setup_DFF_SLICEM_C_R)
                                                     -0.074     2.912    units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[0]
  -------------------------------------------------------------------
                         required time                          2.912    
                         arrival time                          -2.868    
  -------------------------------------------------------------------
                         slack                                  0.044    

Slack (MET) :             0.044ns  (required time - arrival time)
  Source:                 units[44].u/arr/chain/g[8].next_pe.pe/fs_o_reg/C
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Destination:            units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[1]/R
                            (rising edge-triggered cell FDRE clocked by clk  {rise@0.000ns fall@1.500ns period=3.000ns})
  Path Group:             clk
  Path Type:              Setup (Max at Slow Process Corner)
  Requirement:            3.000ns  (clk rise@3.000ns - clk rise@0.000ns)
  Data Path Delay:        2.838ns  (logic 0.602ns (21.215%)  route 2.236ns (78.785%))
  Logic Levels:           6  (LUT3=1 LUT5=1 LUT6=4)
  Clock Path Skew:        -0.009ns (DCD - SCD + CPR)
    Destination Clock Delay (DCD):    0.021ns = ( 3.021 - 3.000 ) 
    Source Clock Delay      (SCD):    0.030ns
    Clock Pessimism Removal (CPR):    0.000ns
  Clock Uncertainty:      0.035ns  ((TSJ^2 + TIJ^2)^1/2 + DJ) / 2 + PE
    Total System Jitter     (TSJ):    0.071ns
    Total Input Jitter      (TIJ):    0.000ns
    Discrete Jitter          (DJ):    0.000ns
    Phase Error              (PE):    0.000ns

    Location             Delay type                Incr(ns)  Path(ns)    Netlist Resource(s)
  -------------------------------------------------------------------    -------------------
                         (clock clk rise edge)        0.000     0.000 r  
                                                      0.000     0.000 r  clk (IN)
                         net (fo=290630, unset)       0.030     0.030    units[44].u/arr/chain/g[8].next_pe.pe/clk
    SLICE_X11Y200        FDRE                                         r  units[44].u/arr/chain/g[8].next_pe.pe/fs_o_reg/C
  -------------------------------------------------------------------    -------------------
    SLICE_X11Y200        FDRE (Prop_EFF_SLICEM_C_Q)
                                                      0.076     0.106 r  units[44].u/arr/chain/g[8].next_pe.pe/fs_o_reg/Q
                         net (fo=62, routed)          0.565     0.671    units[44].u/arr/chain/g[8].next_pe.pe/fs_o_reg_0
    SLICE_X14Y200        LUT3 (Prop_C6LUT_SLICEL_I1_O)
                                                      0.123     0.794 r  units[44].u/arr/chain/g[8].next_pe.pe/qact[0]_i_1__1108/O
                         net (fo=2, routed)           0.153     0.946    units[44].u/arr/chain/g[8].next_pe.pe/qry_reg[19]_0[0]
    SLICE_X14Y200        LUT6 (Prop_H6LUT_SLICEL_I4_O)
                                                      0.090     1.036 f  units[44].u/arr/chain/g[8].next_pe.pe/ureg[3]_i_7__1063/O
                         net (fo=3, routed)           0.417     1.453    units[44].u/arr/chain/g[9].next_pe.pe/v_o[1]_i_2__1063_0
    SLICE_X11Y200        LUT5 (Prop_B6LUT_SLICEM_I4_O)
                                                      0.089     1.542 r  units[44].u/arr/chain/g[9].next_pe.pe/ureg[3]_i_5__1063/O
                         net (fo=3, routed)           0.399     1.941    units[44].u/arr/chain/g[8].next_pe.pe/ureg_reg[3]_1
    SLICE_X12Y199        LUT6 (Prop_H6LUT_SLICEL_I2_O)
                                                      0.099     2.040 r  units[44].u/arr/chain/g[8].next_pe.pe/v_o[1]_i_2__1063/O
                         net (fo=3, routed)           0.385     2.425    units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[1]_1
    SLICE_X11Y199        LUT6 (Prop_B6LUT_SLICEM_I3_O)
                                                      0.037     2.462 f  units[44].u/arr/chain/g[9].next_pe.pe/xreg[1]_i_2__1108/O
                         net (fo=1, routed)           0.096     2.558    units[44].u/arr/chain/g[8].next_pe.pe/xreg_reg[1]_2
    SLICE_X11Y199        LUT6 (Prop_C6LUT_SLICEM_I0_O)
                                                      0.088     2.646 r  units[44].u/arr/chain/g[8].next_pe.pe/xreg[1]_i_1__1108/O
                         net (fo=2, routed)           0.222     2.868    units[44].u/arr/chain/g[9].next_pe.pe/SR[0]
    SLICE_X11Y200        FDRE                                         r  units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[1]/R
  -------------------------------------------------------------------    -------------------

                         (clock clk rise edge)        3.000     3.000 r  
                                                      0.000     3.000 r  clk (IN)
                         net (fo=290630, unset)       0.021     3.021    units[44].u/arr/chain/g[9].next_pe.pe/clk
    SLICE_X11Y200        FDRE                                         r  units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[1]/C
                         clock pessimism              0.000     3.021    
                         clock uncertainty           -0.035     2.986    
    SLICE_X11Y200        FDRE (Setup_DFF2_SLICEM_C_R)
                                                     -0.074     2.912    units[44].u/arr/chain/g[9].next_pe.pe/xreg_reg[1]
  -------------------------------------------------------------------
                         required time                          2.912    
                         arrival time                          -2.868    
  -------------------------------------------------------------------
                         slack                                  0.044    




[cs2401.02@rce rtl]$ 
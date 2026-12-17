[cs2401.02@rce mover]$ cd ~/src/mover && tail -n 60 logs/nwmov-105532.log; for K in mm2s s2mm; do echo "=== $K"; grep -hE "PASS|FAIL|co-simulation finished" build/$K/hls/*.log 2>/dev/null | head; cat build/$K/hls/syn/report/nw_${K}_csynth.rpt; done
        is_active            svr_active_passive_enum           1     SVR_ACTIVE       
        reset_level          svr_reset_level_enum              1     RESET_LEVEL_LOW  
        spec_cfg             svr_spec_cfg_enum                 32    NORMAL           
        clatency             svr_latency                       -     @400             
          transfer_latency   integral                          32    'h0              
      gmem0_cfg              axi_cfg                           -     @401             
        has_checker          integral                          1     'h1              
        has_coverage         integral                          1     'h1              
        id_num               integral                          32    'h1              
        reset_level          reset_level_enum                  32    RESET_LEVEL_LOW  
        drv_type             drv_type_enum                     32    SLAVE            
        write_latency_mode   latency_mode_enum                 32    TRANSACTION_FIRST
        read_latency_mode    latency_mode_enum                 32    TRANSACTION_FIRST
        clatency             axi_latency_gmem0                 -     @417             
          wr_latency         integral                          32    'h0              
          rd_latency         integral                          32    'h0              
      control_cfg            axi_cfg                           -     @402             
        has_checker          integral                          1     'h1              
        has_coverage         integral                          1     'h1              
        id_num               integral                          32    'h1              
        reset_level          reset_level_enum                  32    RESET_LEVEL_LOW  
        drv_type             drv_type_enum                     32    MASTER           
        write_latency_mode   latency_mode_enum                 32    CHANNEL_FIRST    
        read_latency_mode    latency_mode_enum                 32    CHANNEL_FIRST    
        clatency             axi_latency                       -     @450             
          wr_latency         integral                          32    'h0              
          rd_latency         integral                          32    'h0              
      check_ena              integral                          32    'h0              
      cover_ena              integral                          32    'h0              
--------------------------------------------------------------------------------------

UVM_INFO /home/Xilinx/2025.1/Vivado/data/system_verilog/uvm_1.2/xlnx_uvm_package.sv(20867) @ 0: reporter [UVM/COMP/NAMECHECK] This implementation of the component name checks requires DPI to be enabled
////////////////////////////////////////////////////////////////////////////////////
// Inter-Transaction Progress: Completed Transaction / Total Transaction
// Intra-Transaction Progress: Measured Latency / Latency Estimation * 100%
//
// RTL Simulation : "Inter-Transaction Progress" ["Intra-Transaction Progress"] @ "Simulation Time"
////////////////////////////////////////////////////////////////////////////////////
// RTL Simulation : 0 / 3 [n/a] @ "109000"
// RTL Simulation : 1 / 3 [n/a] @ "449000"
// RTL Simulation : 2 / 3 [n/a] @ "777000"
// RTL Simulation : 3 / 3 [n/a] @ "1214000"
////////////////////////////////////////////////////////////////////////////////////
$finish called at time : 1237470 ps : File "/home/Xilinx/2025.1/Vivado/data/system_verilog/uvm_1.2/xlnx_uvm_package.sv" Line 18699
## quit
INFO: xsimkernel Simulation Memory Usage: 508596 KB (Peak: 560664 KB), Simulation CPU Usage: 1850 ms
INFO: [Common 17-206] Exiting xsim at Sun Oct 11 12:11:30 2026...
INFO: [COSIM 212-316] Starting C post checking ...
=== movers_tb (tiny, cosim-sized buffers) ===
  mm2s pairs=1    beats=9      got=9      PASS
  mm2s pairs=2    beats=18     got=18     PASS
  mm2s pairs=3    beats=26     got=26     PASS
  s2mm beats=1      mismatched bytes=0 PASS
  s2mm beats=7      mismatched bytes=0 PASS
  s2mm beats=40     mismatched bytes=0 PASS
=== ALL PASS ===
INFO [HLS SIM]: The maximum depth reached by any hls::stream() instance in the design is 40
INFO: [COSIM 212-1000] *** C/RTL co-simulation finished: PASS ***
INFO: [HLS 200-112] Total CPU user time: 157.35 seconds. Total CPU system time: 4.36 seconds. Total elapsed time: 54.48 seconds; peak allocated memory: 515.750 MB.
INFO: [vitis-run 60-791] Total elapsed time: 0h 0m 58s
=== mm2s


================================================================
== Vitis HLS Report for 'nw_mm2s'
================================================================
* Date:           Sun Oct 11 12:08:11 2026

* Version:        2025.1 (Build 6135595 on May 21 2025)
* Project:        mm2s
* Solution:       hls (Vitis Kernel Flow Target)
* Product family: virtexuplusHBM
* Target device:  xcu50-fsvh2104-2-e


================================================================
== Performance Estimates
================================================================
+ Timing: 
    * Summary: 
    +--------+---------+----------+------------+
    |  Clock |  Target | Estimated| Uncertainty|
    +--------+---------+----------+------------+
    |ap_clk  |  3.33 ns|  2.431 ns|     0.90 ns|
    +--------+---------+----------+------------+

+ Latency: 
    * Summary: 
    +---------+------------+----------+-----------+-----+------------+---------+
    |   Latency (cycles)   |  Latency (absolute)  |     Interval     | Pipeline|
    |   min   |     max    |    min   |    max    | min |     max    |   Type  |
    +---------+------------+----------+-----------+-----+------------+---------+
    |       77|  2147483722|  0.256 us|  7.151 sec|   78|  2147483723|       no|
    +---------+------------+----------+-----------+-----+------------+---------+

    + Detail: 
        * Instance: 
        +---------------------------------------------+----------------------------------+---------+------------+----------+-----------+-----+------------+------------------------------------------------+
        |                                             |                                  |   Latency (cycles)   |  Latency (absolute)  |     Interval     |                    Pipeline                    |
        |                   Instance                  |              Module              |   min   |     max    |    min   |    max    | min |     max    |                      Type                      |
        +---------------------------------------------+----------------------------------+---------+------------+----------+-----------+-----+------------+------------------------------------------------+
        |grp_nw_mm2s_Pipeline_VITIS_LOOP_17_1_fu_116  |nw_mm2s_Pipeline_VITIS_LOOP_17_1  |        2|  2147483647|  6.660 ns|  7.151 sec|    1|  2147483646|  loop auto-rewind stp (delay=0 clock cycles(s))|
        +---------------------------------------------+----------------------------------+---------+------------+----------+-----------+-----+------------+------------------------------------------------+

        * Loop: 
        N/A



================================================================
== Utilization Estimates
================================================================
* Summary: 
+---------------------+---------+------+---------+--------+-----+
|         Name        | BRAM_18K|  DSP |    FF   |   LUT  | URAM|
+---------------------+---------+------+---------+--------+-----+
|DSP                  |        -|     -|        -|       -|    -|
|Expression           |        -|     -|        0|     148|    -|
|FIFO                 |        -|     -|        -|       -|    -|
|Instance             |       15|     -|     3561|    2937|    0|
|Memory               |        -|     -|        -|       -|    -|
|Multiplexer          |        -|     -|        0|     462|    -|
|Register             |        -|     -|      423|       -|    -|
+---------------------+---------+------+---------+--------+-----+
|Total                |       15|     0|     3984|    3547|    0|
+---------------------+---------+------+---------+--------+-----+
|Available SLR        |     1344|  2976|   871680|  435840|  320|
+---------------------+---------+------+---------+--------+-----+
|Utilization SLR (%)  |        1|     0|       ~0|      ~0|    0|
+---------------------+---------+------+---------+--------+-----+
|Available            |     2688|  5952|  1743360|  871680|  640|
+---------------------+---------+------+---------+--------+-----+
|Utilization (%)      |       ~0|     0|       ~0|      ~0|    0|
+---------------------+---------+------+---------+--------+-----+

+ Detail: 
    * Instance: 
    +---------------------------------------------+----------------------------------+---------+----+------+------+-----+
    |                   Instance                  |              Module              | BRAM_18K| DSP|  FF  |  LUT | URAM|
    +---------------------------------------------+----------------------------------+---------+----+------+------+-----+
    |control_s_axi_U                              |control_s_axi                     |        0|   0|   144|   232|    0|
    |gmem0_m_axi_U                                |gmem0_m_axi                       |       15|   0|  2471|  2142|    0|
    |grp_nw_mm2s_Pipeline_VITIS_LOOP_17_1_fu_116  |nw_mm2s_Pipeline_VITIS_LOOP_17_1  |        0|   0|   946|   563|    0|
    +---------------------------------------------+----------------------------------+---------+----+------+------+-----+
    |Total                                        |                                  |       15|   0|  3561|  2937|    0|
    +---------------------------------------------+----------------------------------+---------+----+------+------+-----+

    * DSP: 
    N/A

    * Memory: 
    N/A

    * FIFO: 
    N/A

    * Expression: 
    +----------------------------------------------------------+----------+----+---+----+------------+------------+
    |                       Variable Name                      | Operation| DSP| FF| LUT| Bitwidth P0| Bitwidth P1|
    +----------------------------------------------------------+----------+----+---+----+------------+------------+
    |add_ln16_fu_134_p2                                        |         +|   0|  0|  39|          32|           2|
    |sub_fu_197_p2                                             |         +|   0|  0|  39|          32|           2|
    |grp_nw_mm2s_Pipeline_VITIS_LOOP_17_1_fu_116_out_r_TREADY  |       and|   0|  0|   2|           1|           1|
    |icmp_ln17_fu_149_p2                                       |      icmp|   0|  0|  37|          30|           1|
    |ap_block_state1                                           |        or|   0|  0|   2|           1|           1|
    |empty_fu_175_p3                                           |    select|   0|  0|  29|           1|          29|
    +----------------------------------------------------------+----------+----+---+----+------------+------------+
    |Total                                                     |          |   0|  0| 148|          97|          36|
    +----------------------------------------------------------+----------+----+---+----+------------+------------+

    * Multiplexer: 
    +--------------------------+-----+-----------+-----+-----------+
    |           Name           | LUT | Input Size| Bits| Total Bits|
    +--------------------------+-----+-----------+-----+-----------+
    |ap_NS_fsm                 |  357|         77|    1|         77|
    |ap_done                   |    9|          2|    1|          2|
    |gmem0_0_ARADDR            |   14|          3|   64|        192|
    |gmem0_0_ARLEN             |   14|          3|   32|         96|
    |gmem0_0_ARVALID           |   14|          3|    1|          3|
    |gmem0_0_RREADY            |    9|          2|    1|          2|
    |gmem0_blk_n_AR            |    9|          2|    1|          2|
    |out_r_TDATA_int_regslice  |    9|          2|  128|        256|
    |out_r_TKEEP_int_regslice  |    9|          2|   16|         32|
    |out_r_TLAST_int_regslice  |    9|          2|    1|          2|
    |out_r_TSTRB_int_regslice  |    9|          2|   16|         32|
    +--------------------------+-----+-----------+-----+-----------+
    |Total                     |  462|        100|  262|        696|
    +--------------------------+-----+-----------+-----+-----------+

    * Register: 
    +----------------------------------------------------------+-----+----+-----+-----------+
    |                           Name                           |  FF | LUT| Bits| Const Bits|
    +----------------------------------------------------------+-----+----+-----+-----------+
    |ap_CS_fsm                                                 |   76|   0|   76|          0|
    |ap_done_reg                                               |    1|   0|    1|          0|
    |ap_rst_n_inv                                              |    1|   0|    1|          0|
    |ap_rst_reg_1                                              |    1|   0|    1|          0|
    |ap_rst_reg_2                                              |    1|   0|    1|          0|
    |empty_reg_221                                             |   29|   0|   29|          0|
    |grp_nw_mm2s_Pipeline_VITIS_LOOP_17_1_fu_116_ap_start_reg  |    1|   0|    1|          0|
    |nbeats_read_reg_203                                       |   32|   0|   32|          0|
    |nwords_reg_210                                            |   30|   0|   30|          0|
    |out_r_TDATA_reg                                           |  128|   0|  128|          0|
    |out_r_TKEEP_reg                                           |   16|   0|   16|          0|
    |out_r_TLAST_reg                                           |    1|   0|    1|          0|
    |out_r_TSTRB_reg                                           |   16|   0|   16|          0|
    |sub_reg_236                                               |   32|   0|   32|          0|
    |trunc_ln_reg_215                                          |   58|   0|   58|          0|
    +----------------------------------------------------------+-----+----+-----+-----------+
    |Total                                                     |  423|   0|  423|          0|
    +----------------------------------------------------------+-----+----+-----+-----------+



================================================================
== Interface
================================================================
* Summary: 
+-----------------------+-----+-----+---------------+----------------+--------------+
|       RTL Ports       | Dir | Bits|    Protocol   |  Source Object |    C Type    |
+-----------------------+-----+-----+---------------+----------------+--------------+
|s_axi_control_AWVALID  |   in|    1|          s_axi|         control|        scalar|
|s_axi_control_AWREADY  |  out|    1|          s_axi|         control|        scalar|
|s_axi_control_AWADDR   |   in|    6|          s_axi|         control|        scalar|
|s_axi_control_WVALID   |   in|    1|          s_axi|         control|        scalar|
|s_axi_control_WREADY   |  out|    1|          s_axi|         control|        scalar|
|s_axi_control_WDATA    |   in|   32|          s_axi|         control|        scalar|
|s_axi_control_WSTRB    |   in|    4|          s_axi|         control|        scalar|
|s_axi_control_ARVALID  |   in|    1|          s_axi|         control|        scalar|
|s_axi_control_ARREADY  |  out|    1|          s_axi|         control|        scalar|
|s_axi_control_ARADDR   |   in|    6|          s_axi|         control|        scalar|
|s_axi_control_RVALID   |  out|    1|          s_axi|         control|        scalar|
|s_axi_control_RREADY   |   in|    1|          s_axi|         control|        scalar|
|s_axi_control_RDATA    |  out|   32|          s_axi|         control|        scalar|
|s_axi_control_RRESP    |  out|    2|          s_axi|         control|        scalar|
|s_axi_control_BVALID   |  out|    1|          s_axi|         control|        scalar|
|s_axi_control_BREADY   |   in|    1|          s_axi|         control|        scalar|
|s_axi_control_BRESP    |  out|    2|          s_axi|         control|        scalar|
|ap_clk                 |   in|    1|  ap_ctrl_chain|         nw_mm2s|  return value|
|ap_rst_n               |   in|    1|  ap_ctrl_chain|         nw_mm2s|  return value|
|interrupt              |  out|    1|  ap_ctrl_chain|         nw_mm2s|  return value|
|m_axi_gmem0_AWVALID    |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWREADY    |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWADDR     |  out|   64|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWID       |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWLEN      |  out|    8|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWSIZE     |  out|    3|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWBURST    |  out|    2|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWLOCK     |  out|    2|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWCACHE    |  out|    4|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWPROT     |  out|    3|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWQOS      |  out|    4|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWREGION   |  out|    4|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_AWUSER     |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_WVALID     |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_WREADY     |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_WDATA      |  out|  512|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_WSTRB      |  out|   64|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_WLAST      |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_WID        |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_WUSER      |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARVALID    |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARREADY    |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARADDR     |  out|   64|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARID       |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARLEN      |  out|    8|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARSIZE     |  out|    3|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARBURST    |  out|    2|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARLOCK     |  out|    2|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARCACHE    |  out|    4|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARPROT     |  out|    3|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARQOS      |  out|    4|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARREGION   |  out|    4|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_ARUSER     |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_RVALID     |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_RREADY     |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_RDATA      |   in|  512|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_RLAST      |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_RID        |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_RUSER      |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_RRESP      |   in|    2|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_BVALID     |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_BREADY     |  out|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_BRESP      |   in|    2|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_BID        |   in|    1|          m_axi|           gmem0|       pointer|
|m_axi_gmem0_BUSER      |   in|    1|          m_axi|           gmem0|       pointer|
|out_r_TDATA            |  out|  128|           axis|  out_r_V_data_V|       pointer|
|out_r_TVALID           |  out|    1|           axis|  out_r_V_last_V|       pointer|
|out_r_TREADY           |   in|    1|           axis|  out_r_V_last_V|       pointer|
|out_r_TLAST            |  out|    1|           axis|  out_r_V_last_V|       pointer|
|out_r_TKEEP            |  out|   16|           axis|  out_r_V_keep_V|       pointer|
|out_r_TSTRB            |  out|   16|           axis|  out_r_V_strb_V|       pointer|
+-----------------------+-----+-----+---------------+----------------+--------------+

=== s2mm


================================================================
== Vitis HLS Report for 'nw_s2mm'
================================================================
* Date:           Sun Oct 11 12:09:00 2026

* Version:        2025.1 (Build 6135595 on May 21 2025)
* Project:        s2mm
* Solution:       hls (Vitis Kernel Flow Target)
* Product family: virtexuplusHBM
* Target device:  xcu50-fsvh2104-2-e


================================================================
== Performance Estimates
================================================================
+ Timing: 
    * Summary: 
    +--------+---------+----------+------------+
    |  Clock |  Target | Estimated| Uncertainty|
    +--------+---------+----------+------------+
    |ap_clk  |  3.33 ns|  2.431 ns|     0.90 ns|
    +--------+---------+----------+------------+

+ Latency: 
    * Summary: 
    +---------+---------+----------+----------+-----+-----+------------------------------------------------+
    |  Latency (cycles) |  Latency (absolute) |  Interval |                    Pipeline                    |
    |   min   |   max   |    min   |    max   | min | max |                      Type                      |
    +---------+---------+----------+----------+-----+-----+------------------------------------------------+
    |        ?|        ?|         ?|         ?|    0|    0|  loop auto-rewind stp (delay=0 clock cycles(s))|
    +---------+---------+----------+----------+-----+-----+------------------------------------------------+

    + Detail: 
        * Instance: 
        N/A

        * Loop: 
        +-------------------+---------+---------+----------+-----------+-----------+------+----------+
        |                   |  Latency (cycles) | Iteration|  Initiation Interval  | Trip |          |
        |     Loop Name     |   min   |   max   |  Latency |  achieved |   target  | Count| Pipelined|
        +-------------------+---------+---------+----------+-----------+-----------+------+----------+
        |- VITIS_LOOP_43_1  |        ?|        ?|        71|          1|          1|     ?|       yes|
        +-------------------+---------+---------+----------+-----------+-----------+------+----------+



================================================================
== Utilization Estimates
================================================================
* Summary: 
+---------------------+---------+------+---------+--------+-----+
|         Name        | BRAM_18K|  DSP |    FF   |   LUT  | URAM|
+---------------------+---------+------+---------+--------+-----+
|DSP                  |        -|     -|        -|       -|    -|
|Expression           |        -|     -|        0|     200|    -|
|FIFO                 |        -|     -|        -|       -|    -|
|Instance             |        8|     -|     2609|    2364|    0|
|Memory               |        -|     -|        -|       -|    -|
|Multiplexer          |        -|     -|        0|      72|    -|
|Register             |        -|     -|      849|      32|    -|
+---------------------+---------+------+---------+--------+-----+
|Total                |        8|     0|     3458|    2668|    0|
+---------------------+---------+------+---------+--------+-----+
|Available SLR        |     1344|  2976|   871680|  435840|  320|
+---------------------+---------+------+---------+--------+-----+
|Utilization SLR (%)  |       ~0|     0|       ~0|      ~0|    0|
+---------------------+---------+------+---------+--------+-----+
|Available            |     2688|  5952|  1743360|  871680|  640|
+---------------------+---------+------+---------+--------+-----+
|Utilization (%)      |       ~0|     0|       ~0|      ~0|    0|
+---------------------+---------+------+---------+--------+-----+

+ Detail: 
    * Instance: 
    +-----------------+---------------+---------+----+------+------+-----+
    |     Instance    |     Module    | BRAM_18K| DSP|  FF  |  LUT | URAM|
    +-----------------+---------------+---------+----+------+------+-----+
    |control_s_axi_U  |control_s_axi  |        0|   0|   144|   232|    0|
    |gmem0_m_axi_U    |gmem0_m_axi    |        8|   0|  2465|  2132|    0|
    +-----------------+---------------+---------+----+------+------+-----+
    |Total            |               |        8|   0|  2609|  2364|    0|
    +-----------------+---------------+---------+----+------+------+-----+

    * DSP: 
    N/A

    * Memory: 
    N/A

    * FIFO: 
    N/A

    * Expression: 
    +-----------------------------------------+----------+----+---+----+------------+------------+
    |              Variable Name              | Operation| DSP| FF| LUT| Bitwidth P0| Bitwidth P1|
    +-----------------------------------------+----------+----+---+----+------------+------------+
    |add_ln43_fu_221_p2                       |         +|   0|  0|  38|          31|           1|
    |ap_block_state2_io_grp1                  |       and|   0|  0|   2|           1|           1|
    |ap_block_state71_pp0_stage0_iter70_grp1  |       and|   0|  0|   2|           1|           1|
    |ap_condition_1008                        |       and|   0|  0|   2|           1|           1|
    |ap_condition_739                         |       and|   0|  0|   2|           1|           1|
    |icmp_ln43_1_fu_215_p2                    |      icmp|   0|  0|  39|          32|          32|
    |icmp_ln43_2_fu_231_p2                    |      icmp|   0|  0|  39|          32|          32|
    |icmp_ln43_fu_161_p2                      |      icmp|   0|  0|  39|          32|           1|
    |ap_block_pp0_stage0_01001_grp1           |        or|   0|  0|   2|           1|           1|
    |ap_block_pp0_stage0_11001                |        or|   0|  0|   2|           1|           1|
    |empty_fu_191_p3                          |    select|   0|  0|  31|           1|          31|
    |ap_enable_pp0                            |       xor|   0|  0|   2|           1|           2|
    +-----------------------------------------+----------+----+---+----+------------+------------+
    |Total                                    |          |   0|  0| 200|         135|         105|
    +-----------------------------------------+----------+----+---+----+------------+------------+

    * Multiplexer: 
    +-------------------------+----+-----------+-----+-----------+
    |           Name          | LUT| Input Size| Bits| Total Bits|
    +-------------------------+----+-----------+-----+-----------+
    |ap_done_int              |   9|          2|    1|          2|
    |ap_enable_reg_pp0_iter1  |   9|          2|    1|          2|
    |ap_sig_allocacmp_i_load  |   9|          2|   31|         62|
    |gmem0_blk_n_AW           |   9|          2|    1|          2|
    |gmem0_blk_n_B            |   9|          2|    1|          2|
    |gmem0_blk_n_W            |   9|          2|    1|          2|
    |i_fu_102                 |   9|          2|   31|         62|
    |in_r_TDATA_blk_n         |   9|          2|    1|          2|
    +-------------------------+----+-----------+-----+-----------+
    |Total                    |  72|         16|   68|        136|
    +-------------------------+----+-----------+-----+-----------+

    * Register: 
    +-----------------------------------+-----+----+-----+-----------+
    |                Name               |  FF | LUT| Bits| Const Bits|
    +-----------------------------------+-----+----+-----+-----------+
    |ap_CS_fsm                          |    1|   0|    1|          0|
    |ap_done_reg                        |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter1            |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter10           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter11           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter12           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter13           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter14           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter15           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter16           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter17           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter18           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter19           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter2            |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter20           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter21           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter22           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter23           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter24           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter25           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter26           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter27           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter28           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter29           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter3            |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter30           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter31           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter32           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter33           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter34           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter35           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter36           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter37           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter38           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter39           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter4            |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter40           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter41           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter42           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter43           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter44           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter45           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter46           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter47           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter48           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter49           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter5            |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter50           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter51           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter52           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter53           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter54           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter55           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter56           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter57           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter58           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter59           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter6            |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter60           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter61           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter62           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter63           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter64           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter65           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter66           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter67           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter68           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter69           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter7            |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter70           |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter8            |    1|   0|    1|          0|
    |ap_enable_reg_pp0_iter9            |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter10_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter11_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter12_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter13_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter14_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter15_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter16_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter17_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter18_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter19_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter1_reg   |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter20_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter21_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter22_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter23_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter24_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter25_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter26_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter27_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter28_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter29_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter2_reg   |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter30_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter31_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter32_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter33_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter34_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter35_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter36_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter37_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter38_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter39_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter3_reg   |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter40_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter41_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter42_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter43_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter44_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter45_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter46_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter47_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter48_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter49_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter4_reg   |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter50_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter51_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter52_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter53_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter54_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter55_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter56_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter57_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter58_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter59_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter5_reg   |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter60_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter61_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter62_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter63_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter64_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter65_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter66_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter67_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter68_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter69_reg  |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter6_reg   |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter7_reg   |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter8_reg   |    1|   0|    1|          0|
    |ap_loop_exit_ready_pp0_iter9_reg   |    1|   0|    1|          0|
    |ap_rst_n_inv                       |    1|   0|    1|          0|
    |ap_rst_reg_1                       |    1|   0|    1|          0|
    |ap_rst_reg_2                       |    1|   0|    1|          0|
    |first_iter_0_reg_149               |    1|   0|    1|          0|
    |gmem0_addr_reg_253                 |   64|   0|   64|          0|
    |i_fu_102                           |   31|   0|   31|          0|
    |icmp_ln43_1_reg_265                |    1|   0|    1|          0|
    |icmp_ln43_2_reg_269                |    1|   0|    1|          0|
    |t_data_reg_273                     |  512|   0|  512|          0|
    |zext_ln43_reg_260                  |   31|   0|   64|         33|
    |icmp_ln43_2_reg_269                |   64|  32|    1|          0|
    +-----------------------------------+-----+----+-----+-----------+
    |Total                              |  849|  32|  819|         33|
    +-----------------------------------+-----+----+-----+-----------+



================================================================
== Interface
================================================================
* Summary: 
+-----------------------+-----+-----+---------------+---------------+--------------+
|       RTL Ports       | Dir | Bits|    Protocol   | Source Object |    C Type    |
+-----------------------+-----+-----+---------------+---------------+--------------+
|s_axi_control_AWVALID  |   in|    1|          s_axi|        control|        scalar|
|s_axi_control_AWREADY  |  out|    1|          s_axi|        control|        scalar|
|s_axi_control_AWADDR   |   in|    6|          s_axi|        control|        scalar|
|s_axi_control_WVALID   |   in|    1|          s_axi|        control|        scalar|
|s_axi_control_WREADY   |  out|    1|          s_axi|        control|        scalar|
|s_axi_control_WDATA    |   in|   32|          s_axi|        control|        scalar|
|s_axi_control_WSTRB    |   in|    4|          s_axi|        control|        scalar|
|s_axi_control_ARVALID  |   in|    1|          s_axi|        control|        scalar|
|s_axi_control_ARREADY  |  out|    1|          s_axi|        control|        scalar|
|s_axi_control_ARADDR   |   in|    6|          s_axi|        control|        scalar|
|s_axi_control_RVALID   |  out|    1|          s_axi|        control|        scalar|
|s_axi_control_RREADY   |   in|    1|          s_axi|        control|        scalar|
|s_axi_control_RDATA    |  out|   32|          s_axi|        control|        scalar|
|s_axi_control_RRESP    |  out|    2|          s_axi|        control|        scalar|
|s_axi_control_BVALID   |  out|    1|          s_axi|        control|        scalar|
|s_axi_control_BREADY   |   in|    1|          s_axi|        control|        scalar|
|s_axi_control_BRESP    |  out|    2|          s_axi|        control|        scalar|
|ap_clk                 |   in|    1|  ap_ctrl_chain|        nw_s2mm|  return value|
|ap_rst_n               |   in|    1|  ap_ctrl_chain|        nw_s2mm|  return value|
|interrupt              |  out|    1|  ap_ctrl_chain|        nw_s2mm|  return value|
|in_r_TVALID            |   in|    1|           axis|  in_r_V_last_V|       pointer|
|in_r_TREADY            |  out|    1|           axis|  in_r_V_last_V|       pointer|
|in_r_TLAST             |   in|    1|           axis|  in_r_V_last_V|       pointer|
|m_axi_gmem0_AWVALID    |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWREADY    |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWADDR     |  out|   64|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWID       |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWLEN      |  out|    8|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWSIZE     |  out|    3|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWBURST    |  out|    2|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWLOCK     |  out|    2|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWCACHE    |  out|    4|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWPROT     |  out|    3|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWQOS      |  out|    4|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWREGION   |  out|    4|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_AWUSER     |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_WVALID     |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_WREADY     |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_WDATA      |  out|  512|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_WSTRB      |  out|   64|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_WLAST      |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_WID        |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_WUSER      |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARVALID    |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARREADY    |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARADDR     |  out|   64|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARID       |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARLEN      |  out|    8|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARSIZE     |  out|    3|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARBURST    |  out|    2|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARLOCK     |  out|    2|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARCACHE    |  out|    4|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARPROT     |  out|    3|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARQOS      |  out|    4|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARREGION   |  out|    4|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_ARUSER     |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_RVALID     |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_RREADY     |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_RDATA      |   in|  512|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_RLAST      |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_RID        |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_RUSER      |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_RRESP      |   in|    2|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_BVALID     |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_BREADY     |  out|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_BRESP      |   in|    2|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_BID        |   in|    1|          m_axi|          gmem0|       pointer|
|m_axi_gmem0_BUSER      |   in|    1|          m_axi|          gmem0|       pointer|
|in_r_TDATA             |   in|  512|           axis|  in_r_V_data_V|       pointer|
|in_r_TKEEP             |   in|   64|           axis|  in_r_V_keep_V|       pointer|
|in_r_TSTRB             |   in|   64|           axis|  in_r_V_strb_V|       pointer|
+-----------------------+-----+-----+---------------+---------------+--------------+

[cs2401.02@rce mover]$ 
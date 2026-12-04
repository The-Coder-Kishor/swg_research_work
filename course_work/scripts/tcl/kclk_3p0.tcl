# Kernel clock 0 timed at 3.0 ns during implementation (copy of kclk_2p5.tcl, 2026-11-30): probe whether the auto-scaler then signs off above the platform 300 MHz target (300 MHz chips auto-scale to 301.4-301.8 and are capped at 300).
# flow times it at 3.33 ns; a tighter target gave them +33 % in the shell. Pre-opt_design hook.
set KCLK_PERIOD 3.0
if {![info exists KCLK_PERIOD]} { error "kclk_override.tcl: KCLK_PERIOD not set" }
set mmcm level0_i/ulp/ulp_ucs/inst/aclk_kernel_00_hierarchy/clkwiz_aclk_kernel_00/inst/CLK_CORE_DRP_I/clk_inst/mmcme4_adv_inst
set pin_in  [get_pins $mmcm/CLKIN1]
set pin_out [get_pins $mmcm/CLKOUT0]
if {[llength $pin_in] != 1 || [llength $pin_out] != 1} { error "kclk_override.tcl: MMCM pins not found" }
set p_in [get_property PERIOD [get_clocks -of_objects $pin_in]]
set num [expr {round($p_in * 1000)}]
set den [expr {round($KCLK_PERIOD * 1000)}]
create_generated_clock -name clk_kernel_00_unbuffered_net -source $pin_in \
    -multiply_by $num -divide_by $den $pin_out
set p_new [get_property PERIOD [get_clocks clk_kernel_00_unbuffered_net]]
puts "SWG_KCLK: kernel clock 0 redefined: input $p_in ns -> period $p_new ns (target $KCLK_PERIOD)"
if {abs($p_new - $KCLK_PERIOD) > 0.01} { error "kclk_override.tcl: period $p_new != $KCLK_PERIOD" }

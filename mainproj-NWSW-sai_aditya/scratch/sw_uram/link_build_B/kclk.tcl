# v++ builds a non-default kernel clock (--kernel_frequency 333) with a 100 MHz generated clock
# for aclk_kernel_00. Redefine it so placement and routing work toward the real period.
set m [get_cells -hier -filter {REF_NAME == MMCME4_ADV && NAME =~ *clkwiz_aclk_kernel_00*}]
create_generated_clock -name clk_kernel_00_unbuffered_net -source [get_pins $m/CLKIN1] -multiply_by $::env(KMUL) -divide_by $::env(KDIV) [get_pins $m/CLKOUT0]
puts "KCLK: kernel_00 period [get_property PERIOD [get_clocks clk_kernel_00_unbuffered_net]]"
source /home/cs2401.02/uram/sw13/link/pblk.tcl

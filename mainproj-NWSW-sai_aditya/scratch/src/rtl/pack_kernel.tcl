set root [pwd]
create_project -force pack_proj $root/pack_proj -part xcu50-fsvh2104-2-e
add_files -norecurse [list nw_pe.v nw_chain.v nw_array3.v nw_unit.v nw_wcap.v nw_top.v nw_axis.v nw_kernel.v]
set_property top nw_kernel [current_fileset]
update_compile_order -fileset sources_1
ipx::package_project -root_dir $root/ip -vendor xilinx.com -library user -taxonomy /UserIP -import_files -set_current false
ipx::unload_core $root/ip/component.xml
ipx::edit_ip_in_project -upgrade true -name tmp_edit_project -directory $root/ip $root/ip/component.xml
set core [ipx::current_core]
set_property core_revision 2 $core
foreach up [ipx::get_user_parameters] {
    ipx::remove_user_parameter [get_property NAME $up] $core
}
ipx::associate_bus_interfaces -busif s_axis -clock ap_clk $core
ipx::associate_bus_interfaces -busif m_axis -clock ap_clk $core
ipx::associate_bus_interfaces -clock ap_clk -reset ap_rst_n $core
set_property supported_families {} $core
set_property auto_family_support_level level_2 $core
ipx::create_xgui_files $core
ipx::update_checksums $core
ipx::check_integrity -kernel $core
ipx::save_core $core
close_project -delete
package_xo -xo_path $root/nw_kernel.xo -kernel_name nw_kernel -ip_directory $root/ip -kernel_xml $root/kernel.xml
puts "PACKAGED $root/nw_kernel.xo"

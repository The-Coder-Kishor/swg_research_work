# Chip builds (v++ -c --hls.pre_tcl): the m_axi read buffers are 512 bits wide, so each costs ~7.5 RAMB36 regardless of
# depth (gmem0 + gmem3 + gmem1 = 16 RAMB36 per CU). With 4 x 64 RAMB36 pointer stores a CU needs 272, and two CUs pinned to
# SLR0 need 560 of the 552 sites (build 144659 impl DRC UTLZ-1). The design uses no URAM, so put the buffers there.
config_interface -m_axi_buffer_impl uram

#!/bin/bash
# Make a U50 platform copy that Vitis/Vivado 2025.1 can link against: platforms/xilinx_u50_gen3x16_xdma_5_202210_1/.
# Why: the platform's only encrypted IP file, clk_metadata_adapter_v1_0_vl_rfs.v (ulp clock adapters), carries a 2019.1
# envelope (key xilinxt_2019_02); Vivado 2025.1 ships only xilinxt_2025.1-2029.x and fails ("Error generated from
# encrypted envelope", build 144431). Vivado 2023.1 synthesises that module to 0 cells with clk_out on the same net as
# clk_in (diag 145358), a pure wire (BD clock metadata only); the xsa also holds AMD's plain-text copy of the same module
# (other_ipdefs), which replaces the encrypted one; same platform name, same static shell, so xclbins load on the card unchanged.
set -eo pipefail
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)
N=xilinx_u50_gen3x16_xdma_5_202210_1; SRC=${SRC_PLATFORM_REPO:-/home/Xilinx/opt/xilinx/platforms}/$N; DST=$REPO/platforms/$N
F=iprepo/ipdefs/ii_infra_ipdefs/clk_metadata_adapter_v1_0/hdl/clk_metadata_adapter_v1_0_vl_rfs.v
rm -rf $DST; mkdir -p $(dirname $DST); cp -a $SRC $DST; chmod -R u+w $DST
T=$(mktemp -d); mkdir -p $T/$(dirname $F)
# AMD ships the same module in plain text in the same xsa (other_ipdefs/...: assign clk_out=clk_in;): use that file.
unzip -p $SRC/hw/hw.xsa ${F/ii_infra_ipdefs/other_ipdefs} > $T/$F
( cd $T && zip -q $DST/hw/hw.xsa $F )
unzip -p $DST/hw/hw.xsa $F | grep -q "assign clk_out=clk_in" && echo "PLATFORM_OK $DST" || { echo "patch failed"; exit 1; }
rm -rf $T

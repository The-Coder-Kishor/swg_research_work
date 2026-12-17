#!/usr/bin/env bash
#SBATCH -p debug
#SBATCH --exclude=node05
#SBATCH -c 4
#SBATCH --mem=24G
#SBATCH --time=02:00:00
# usage: sbatch arr_run.sh <nw|sw> <P> <MAXS> <tag>
source /home/cs2401.02/uram/rtl12/env.sh >/dev/null 2>&1
K=$1; P=$2; MS=$3; T=$4
D=/home/cs2401.02/uram/nw_uram/arr/$T
rm -rf "$D"; mkdir -p "$D"; cd "$D"
if [ $K = nw ]; then
  cp ../../rtl/nw_pe.v ../../rtl/nw_chain.v ../../rtl/nw_array.v ../../rtl/synth_array.tcl .
else
  cp /home/cs2401.02/uram/sw13/rtl/sw_pe.v /home/cs2401.02/uram/sw13/rtl/sw_chain.v /home/cs2401.02/uram/sw13/rtl/sw_array.v .
  sed -e "s/nw_pe.v/sw_pe.v/; s/nw_chain.v/sw_chain.v/; s/nw_array.v/sw_array.v/; s/-top nw_array/-top sw_array/" ../../rtl/synth_array.tcl > synth_array.tcl
fi
vivado -mode batch -nojournal -log viv.log -source synth_array.tcl -tclargs $P 256 $MS 3.0
rm -rf .Xil

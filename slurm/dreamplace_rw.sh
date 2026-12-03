#!/bin/bash
# RapidWright <-> Interchange conversions for the DREAMPlaceFPGA experiment (tools/dreamplace/rw_if.py).
# Usage: RW_ARGS="device xcvu3p-ffvc1517-1-e /path/out.device" sbatch slurm/dreamplace_rw.sh
#        RW_ARGS="netlist <routed.dcp> <out_dir>"   |   RW_ARGS="phys2dcp <netlist> <phys> <xdc> <out.dcp> --ooc"
#SBATCH -J dreamplace_rw
#SBATCH --cpus-per-task=4
#SBATCH --mem=64G
#SBATCH --time=03:00:00
#SBATCH --exclude=node01,node04,node05,node08   # node05: Vivado lacks libtinfo.so.5 (RapidWright EDIF conversion hangs)
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"
source /home/Xilinx/2025.1/Vivado/settings64.sh >/dev/null 2>&1   # RapidWright calls Vivado to write a readable EDIF
export JAVA_HOME=/home/Xilinx/2025.1/Vivado/tps/lnx64/jre21.0.1_12
export PATH=$JAVA_HOME/bin:$PATH
export JAVA_TOOL_OPTIONS="-Xmx56g"
echo "[dp_rw] $(hostname) RW_ARGS=$RW_ARGS"
/usr/bin/time -v $HOME/tools/rapidwright_venv/bin/python3 tools/dreamplace/rw_if.py $RW_ARGS 2>&1 | grep -v "^\s*\(Page\|Minor\|Major\|Swaps\|File sys\|Socket\|Signals\|Average\|Voluntary\|Involuntary\)"
echo DP_RW_DONE

#!/bin/bash
# RapidWright analysis of a routed DCP (no Vitis): per-engine placement boxes / clock regions / SLRs, top fanout and
# longest nets, draft per-engine pblocks. Usage: DCP=<routed.dcp> RW_OUT=<dir> sbatch slurm/rw.sh
#SBATCH -J swg_rw
#SBATCH --cpus-per-task=4
#SBATCH --mem=48G
#SBATCH --time=04:00:00
#SBATCH --exclude=node01,node04,node05,node08   # node05: Vivado lacks libtinfo.so.5 (RapidWright EDIF conversion hangs)
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"
source /home/Xilinx/2025.1/Vivado/settings64.sh >/dev/null 2>&1   # Vivado on PATH: RapidWright auto-writes a readable EDIF
export JAVA_HOME=${JAVA_HOME:-/home/Xilinx/2025.1/Vivado/tps/lnx64/jre21.0.1_12}
export PATH=$JAVA_HOME/bin:$PATH
export JAVA_TOOL_OPTIONS="-Xmx40g"
mkdir -p "$RW_OUT"
echo "DCP=$DCP RW_OUT=$RW_OUT"; java -version 2>&1 | head -1
$HOME/tools/rapidwright_venv/bin/python3 tools/rw_analyze.py "$DCP" "$RW_OUT"

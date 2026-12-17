#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
P="${1:?usage: ./run_pack.sh <P> <NA> <MAXN> <MAXS>}"
NA="${2:?NA}"
MAXN="${3:?MAXN}"
MAXS="${4:?MAXS}"

mkdir -p logs
N="nwpack_p${P}_a${NA}_n${MAXN}_s${MAXS}"
D="pack_p${P}_a${NA}_n${MAXN}_s${MAXS}"
CMD="source ./env.sh >/dev/null; rm -rf $D; mkdir -p $D; cd $D; cp ../nw_pe.v ../nw_chain.v ../nw_array3.v ../nw_unit.v ../nw_wcap.v ../nw_top.v ../nw_axis.v ../kernel.xml ../pack_kernel.tcl .; sed 's/parameter P = 25,/parameter P = $P,/; s/parameter NA = 90,/parameter NA = $NA,/; s/parameter MAXN = 256,/parameter MAXN = $MAXN,/; s/parameter MAXS = 8,/parameter MAXS = $MAXS,/' ../nw_kernel.v > nw_kernel.v; grep -E 'parameter (P|NA|MAXN|MAXS) ' nw_kernel.v; vivado -mode batch -source pack_kernel.tcl"

sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 \
       --cpus-per-task=4 --mem=16G --time=01:00:00 --exclude=node05 \
       --output="logs/$N-%j.log" --wrap="$CMD"
echo "log: logs/$N-<jobid>.log"
echo "output: $D/nw_kernel.xo"

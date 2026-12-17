#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
MODE="${1:?usage: ./run_sw.sh arr <P> <MAXN> <MAXS> [period]}"
mkdir -p logs
case "$MODE" in
  arr)
    P="${2:?P}"; MAXN="${3:?MAXN}"; MAXS="${4:?MAXS}"; T="${5:-3.0}"
    N="swrtl_arr_p${P}_n${MAXN}_s${MAXS}_t${T}"
    D="syn_arr_p${P}_n${MAXN}_s${MAXS}_t${T}"
    CMD="source ./env.sh >/dev/null; rm -rf $D; mkdir -p $D; cd $D; cp ../sw_pe.v ../sw_chain.v ../sw_array.v ../synth_array.tcl .; vivado -mode batch -source synth_array.tcl -tclargs $P $MAXN $MAXS $T"
    ;;
  *) echo "mode must be arr"; exit 1 ;;
esac
sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 --cpus-per-task=8 --mem=32G --time=02:00:00 --exclude=node05 --output="logs/$N-%j.log" --wrap="$CMD"
echo "reports: $D/util_route.rpt $D/timing_route.rpt $D/worst20.rpt"

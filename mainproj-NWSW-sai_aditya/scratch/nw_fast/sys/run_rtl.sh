#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
MODE="${1:?usage: ./run_rtl.sh <sim|synth|arr|top> ...  synth <P> [period] | arr <P> <MAXN> <MAXS> [period] | top <P> <NA> <MAXN> <MAXS> [period] | sim <P>}"

mkdir -p logs
TIME=01:00:00
MEM=16G

case "$MODE" in
  sim)
    P="${2:?P}"
    N="nwrtl_sim_p${P}"
    CMD="source ./env.sh >/dev/null; rm -rf sim_p$P; mkdir -p sim_p$P; cd sim_p$P; cp ../vectors.txt .; xvlog ../nw_pe.v ../nw_chain.v ../tb_nw_chain.v && xelab tb_nw_chain -generic_top P=$P -generic_top MAXN=4096 -generic_top AW=12 -s simp -debug off && xsim simp -runall"
    ;;
  synth)
    P="${2:?P}"
    T="${3:-3.5}"
    SUF=""
    if [ "$T" != "3.5" ]; then SUF="_t$T"; fi
    N="nwrtl_synth_p${P}${SUF}"
    D="syn_p${P}${SUF}"
    CMD="source ./env.sh >/dev/null; rm -rf $D; mkdir -p $D; cd $D; cp ../nw_pe.v ../nw_chain.v ../synth.tcl .; vivado -mode batch -source synth.tcl -tclargs $P $T"
    ;;
  swsynth)
    P="${2:?P}"
    T="${3:-3.5}"
    SUF=""
    if [ "$T" != "3.5" ]; then SUF="_t$T"; fi
    N="swrtl_synth_p${P}${SUF}"
    D="syn_sw_p${P}${SUF}"
    CMD="source ./env.sh >/dev/null; rm -rf $D; mkdir -p $D; cd $D; cp ../sw_pe.v ../sw_chain.v ../synth_sw.tcl .; vivado -mode batch -source synth_sw.tcl -tclargs $P $T"
    ;;
  arr)
    P="${2:?P}"
    MAXN="${3:?MAXN}"
    MAXS="${4:?MAXS}"
    T="${5:-3.5}"
    SUF=""
    if [ "$T" != "3.5" ]; then SUF="_t$T"; fi
    N="nwrtl_arr_p${P}_n${MAXN}_s${MAXS}${SUF}"
    D="syn_arr_p${P}_n${MAXN}_s${MAXS}${SUF}"
    CMD="source ./env.sh >/dev/null; rm -rf $D; mkdir -p $D; cd $D; cp ../nw_pe.v ../nw_chain.v ../nw_array.v ../synth_array.tcl .; vivado -mode batch -source synth_array.tcl -tclargs $P $MAXN $MAXS $T"
    ;;
  top)
    P="${2:?P}"
    NA="${3:?NA}"
    MAXN="${4:?MAXN}"
    MAXS="${5:?MAXS}"
    T="${6:-3.5}"
    STRAT="${7:-}"
    SUF=""
    if [ "$T" != "3.5" ]; then SUF="_t$T"; fi
    if [ -n "$STRAT" ]; then SUF="${SUF}_$STRAT"; fi
    N="nwrtl_top_p${P}_a${NA}_n${MAXN}_s${MAXS}${SUF}"
    D="syn_top_p${P}_a${NA}_n${MAXN}_s${MAXS}${SUF}"
    TIME=05:00:00
    MEM=64G
    CMD="source ./env.sh >/dev/null; rm -rf $D; mkdir -p $D; cd $D; cp ../nw_pe.v ../nw_chain.v ../nw_array3.v ../nw_unit.v ../nw_wcap.v ../nw_top.v ../synth_top.tcl .; vivado -mode batch -source synth_top.tcl -tclargs $P $NA $MAXN $MAXS $T $STRAT"
    ;;
  *)
    echo "mode must be sim, synth, arr or top"; exit 1 ;;
esac

sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 \
       --cpus-per-task=8 --mem="$MEM" --time="$TIME" --exclude=node05 \
       --output="logs/$N-%j.log" --wrap="$CMD"
echo "log: logs/$N-<jobid>.log"
if [ "$MODE" != "sim" ]; then
  echo "reports: $D/util_route.rpt $D/timing_route.rpt $D/worst_path.rpt"
fi

#!/bin/bash
# scripts/link_xo.sh (2026-11-21, notes/flow/FAST_FLOW.md): v++ LINK ONLY from a stored .xo (no HLS compile), with a
# persistent IP cache, optional stop after placement (placer gate files), and --from_step resume.
# Generalises notes/rapidwright/reloc_cu/build_cu_xo.sh. Runs inside an sbatch job (scripts/submit.sh), node02/03/06 only.
#
# Required: NAME=<output build name (builds/<NAME>/)>  XO=<abs path of the .xo>
# Connectivity (one of):
#   CFG=<abs link.cfg>                         use this file as is (e.g. a vadd cfg, or builds/<x>/link.cfg)
#   NK=<CUs> [K=seq_align_multiple_static] [LINK_SLR="1:SLR0 2:SLR1 ..."]   writes the dphls sp= map of build_hw_*.sh
# Hooks (same names as scripts/build_hw_wf4.sh / notes/short/build_hw_short.sh):
#   RW_PBLOCK_TCL=<abs tcl>  -> run.impl_1.STEPS.OPT_DESIGN.TCL.PRE
#   RW_POST_TCL=<name in scripts/tcl or abs> (default post_route.tcl) -> ROUTE_DESIGN.TCL.POST; SAVE_DCP=1 keeps routed.dcp
#   RW_PLACE_DIR=<directive> -> PLACE_DESIGN.ARGS.DIRECTIVE;  VPP_CLK=<extra v++ args>;  VPP_EXTRA=<more v++ args>
# Speed options:
#   IPCACHE_DIR=<dir> (default /home/$USER/.vpp_ipcache/$IPCACHE_KEY on NFS; IPCACHE_KEY default u50_xdma5_202210 = one
#                     cache per platform, because ~all block-synth runs are platform IPs shared by every kernel;
#                     IPCACHE_KEY=<kernel> gives a per-kernel cache; IPCACHE_DIR=job -> old behaviour, per-job cache)
#   STOP_AT=synth|opt|place|route   stop the link after that step (v++ --to_step). place: the hook
#                     scripts/tcl/post_place_gate.tcl writes congestion / WNS reports; v++'s placed DCP is copied (COPY_PLACED_DCP=0: skip)
#                     and they are copied to builds/<NAME>/place/ together with the Phase 4.3.1 placer table.
#   FROM_DIR=<scratch dir of an earlier link_xo.sh run, same node>  FROM_STEP=<v++ link step, e.g. vpl.impl.route_design>
#                     resume that run in place (no rm), optionally with a new STOP_AT.
#   SRC_BUILD=<build>  copy its build_params DEFS line + git_rev.txt (run_hw_*.sh greps build_params for flags).
set -eo pipefail
unset XILINX_XRT
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
: ${NAME:?} ${XO:?}
PLAT=$PLATFORM_REPO_PATHS/xilinx_u50_gen3x16_xdma_5_202210_1/xilinx_u50_gen3x16_xdma_5_202210_1.xpfm
XOB=$(basename $XO)
K=${K:-${XOB%.xo}}   # kernel name = .xo basename (seq_align_multiple_static.xo, vadd.xo)
OUT=$REPO/builds/$NAME; mkdir -p $OUT
TL=$OUT/link_xo_times.txt
ts() { echo "$(date -Is) $*" | tee -a $TL; }
T0=$(date +%s)
if [ -n "${FROM_DIR:-}" ]; then
  W=$FROM_DIR; cd $W; : ${FROM_STEP:?FROM_DIR needs FROM_STEP}
  # without the kept v++ temp dir, --from_step silently restarts from system_link (measured): refuse instead
  [ -d $W/_x/link/vivado/vpl/prj ] || { echo "FROM_DIR $W has no _x/link/vivado/vpl/prj (temps deleted / other node): use scripts/tcl/resume_from_placed.tcl on builds/$NAME/place/placed.dcp"; exit 3; }
  ts "RESUME host=$(hostname) job=${SLURM_JOB_ID:-local} dir=$W from_step=$FROM_STEP stop_at=${STOP_AT:-end}"
else
  W=/scratch/$USER/tpack/${NAME}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W
  cp $XO $XOB
  ts "START host=$(hostname) job=${SLURM_JOB_ID:-local} dir=$W xo=$XO K=$K stop_at=${STOP_AT:-end}"
  if [ -n "${CFG:-}" ]; then cp $CFG link.cfg
  else
    : ${NK:?NK or CFG required}
    {
      echo "[connectivity]"; echo "nk=$K:$NK"
      for k in $(seq 0 $((NK-1))); do c=${K}_$((k+1)); b=$((3*k))
        echo "sp=$c.querys:HBM[$b]"; echo "sp=$c.references:HBM[$b]"
        echo "sp=$c.query_lengths:HBM[$((b+1))]"; echo "sp=$c.reference_lengths:HBM[$((b+1))]"; echo "sp=$c.penalties:HBM[$((b+1))]"
        echo "sp=$c.tb_is:HBM[$((b+2))]"; echo "sp=$c.tb_js:HBM[$((b+2))]"; echo "sp=$c.tb_streams:HBM[$((b+2))]"
      done
      if [ -n "${LINK_SLR:-}" ]; then for cs in $LINK_SLR; do echo "slr=${K}_${cs%%:*}:${cs##*:}"; done; fi
    } > link.cfg
  fi
  cp link.cfg $OUT/
  if [ -n "${SRC_BUILD:-}" ]; then
    sed -E "1s/^NAME=[^ ]+/NAME=$NAME/" $REPO/builds/$SRC_BUILD/build_params.txt | head -1 > $OUT/build_params.txt
    cp $REPO/builds/$SRC_BUILD/git_rev.txt $OUT/ 2>/dev/null || true
  fi
fi
echo "LINK_XO XO=$XO K=$K NK=${NK:-} CFG=${CFG:-} LINK_SLR=${LINK_SLR:-} RW_PBLOCK_TCL=${RW_PBLOCK_TCL:-} RW_POST_TCL=${RW_POST_TCL:-} RW_PLACE_DIR=${RW_PLACE_DIR:-} SAVE_DCP=${SAVE_DCP:-} IPCACHE_DIR=${IPCACHE_DIR:-} STOP_AT=${STOP_AT:-} FROM_DIR=${FROM_DIR:-} FROM_STEP=${FROM_STEP:-} VPP_EXTRA=${VPP_EXTRA:-} host=$(hostname) job=${SLURM_JOB_ID:-}" >> $OUT/build_params.txt

# persistent IP cache (NFS, shared across nodes / jobs)
IPCACHE_DIR=${IPCACHE_DIR:-/home/$USER/.vpp_ipcache/${IPCACHE_KEY:-u50_xdma5_202210}}
IPC=""; [ "$IPCACHE_DIR" != "job" ] && { mkdir -p $IPCACHE_DIR; IPC="--remote_ip_cache $IPCACHE_DIR"; }
# cache hits = sum of "Number of hits" over entries (manage_ipcache), before vs after this link
ipc_hits() { [ -n "$IPC" ] && manage_ipcache -c $IPCACHE_DIR -r 2>/dev/null | awk '/CacheID/{n++} /Number of hits/{h+=$4} END{print n+0, h+0}' || echo "0 0"; }
read N_IPC0 H_IPC0 < <(ipc_hits)

case "${STOP_AT:-}" in
  "") TO="";; synth) TO="--to_step vpl.synth";; opt) TO="--to_step vpl.impl.opt_design";;
  place) TO="--to_step vpl.impl.place_design";; route) TO="--to_step vpl.impl.route_design";;
  *) TO="--to_step $STOP_AT";;
esac
FROM=""; [ -n "${FROM_STEP:-}" ] && FROM="--from_step $FROM_STEP"
# v++ deletes _x/link when a --to_step link ends (measured, vadd 131280), so a stopped link must keep its temps to resume
KEEP=""; if [ -n "${STOP_AT:-}${FROM_STEP:-}" ] || [ "${SAVE_TEMPS:-0}" = 1 ]; then KEEP="--save-temps"; fi
POST=${RW_POST_TCL:-post_route.tcl}; [ "${POST#/}" = "$POST" ] && POST=$REPO/scripts/tcl/$POST
export PRESCALE_OUT=$OUT/impl; mkdir -p $PRESCALE_OUT
export PLACE_OUT=$W/place PLACE_DCP=${PLACE_DCP:-0} SAVE_DCP RW_SAVE_DCP
mkdir -p $PLACE_OUT
t1=$(date +%s)
set +e
v++ -l -t hw --platform $PLAT --config link.cfg ${VPP_CLK:-} -j ${SLURM_CPUS_PER_TASK:-8} $IPC $TO $FROM $KEEP \
    --vivado.prop run.impl_1.STEPS.ROUTE_DESIGN.TCL.POST=$POST \
    ${RW_PBLOCK_TCL:+--vivado.prop run.impl_1.STEPS.OPT_DESIGN.TCL.PRE=$RW_PBLOCK_TCL} \
    ${RW_PLACE_DIR:+--vivado.prop run.impl_1.STEPS.PLACE_DESIGN.ARGS.DIRECTIVE=$RW_PLACE_DIR} \
    --linkhook.do_last vpl.impl.place_design,$REPO/scripts/tcl/post_place_gate.tcl ${VPP_EXTRA:-} \
    --temp_dir _x --report_dir _x/reports --log_dir _x/logs -o $NAME.xclbin $XOB 2>&1 | tee -a vpp_link.log
RC=${PIPESTATUS[0]}
set -e
t2=$(date +%s); echo "link_xo_seconds=$((t2-t1)) rc=$RC stop_at=${STOP_AT:-end} from_step=${FROM_STEP:-}" >> $OUT/build_params.txt
ts "V++ END rc=$RC seconds=$((t2-t1))"

# ---- timeline + IP cache stats (stage boundaries from vpp_link.log) ----
grep -E "^\[[0-9:]+\] (Starting|Finished|Run vpl)" vpp_link.log > $OUT/link_xo_stages.txt 2>/dev/null || true
read N_IPC1 H_IPC1 < <(ipc_hits)
NSYN=$(grep -oE "Block-level synthesis in progress, [0-9]+ of [0-9]+ jobs" vpp_link.log | tail -1 | grep -oE "of [0-9]+" | tr -dc 0-9)
SYN_S=$(awk '/Step synth: Started/{s=$1} /Step synth: Completed/{e=$1} END{print s, e}' vpp_link.log | tr -d '[]')
echo "$(date -Is) block_synth_jobs=${NSYN:-0} synth_window=[$SYN_S] ipcache=$IPCACHE_DIR entries $N_IPC0->$N_IPC1 hits $H_IPC0->$H_IPC1 (+$((H_IPC1-H_IPC0)))" | tee -a $OUT/ipcache_stats.txt
IMPL=$(find _x -type d -path "*prj.runs/impl_1" | head -1)

# ---- placer gate files (also when placement died before the hook: runme.log + table if present) ----
if [ -n "$IMPL" ] && [ -f $IMPL/runme.log ] && grep -q "place_design\|Phase 1 Placer" $IMPL/runme.log; then
  grep -A44 "Phase 4.3.1 Print Estimated Congestion" $IMPL/runme.log | head -46 > $PLACE_OUT/placer_table.txt || true
  grep -c "Place 46-14" $IMPL/runme.log > $PLACE_OUT/place_46_14_count.txt || true
  cp $IMPL/runme.log $PLACE_OUT/runme_impl.log || true
fi
[ "${STOP_AT:-}" = place ] && [ "${COPY_PLACED_DCP:-0}" = 1 ] && [ -n "$IMPL" ] && [ -f $IMPL/level0_wrapper_placed.dcp ] && cp $IMPL/level0_wrapper_placed.dcp $PLACE_OUT/placed.dcp || true
# the hook already copied runme.log (v++ without --save-temps deletes _x/link); derive the table from whichever exists
[ -f $PLACE_OUT/runme_impl.log ] && [ ! -s $PLACE_OUT/placer_table.txt ] && { grep -A44 "Phase 4.3.1 Print Estimated Congestion" $PLACE_OUT/runme_impl.log | head -46 > $PLACE_OUT/placer_table.txt; grep -c "Place 46-14" $PLACE_OUT/runme_impl.log > $PLACE_OUT/place_46_14_count.txt; } || true
if [ -n "$(ls $PLACE_OUT 2>/dev/null)" ]; then
  mkdir -p $OUT/place; rsync -a $PLACE_OUT/ $OUT/place/
  ts "PLACE FILES -> $OUT/place ($(ls $OUT/place | tr '\n' ' '))"
fi
[ $RC -ne 0 ] && { ts "LINK FAILED rc=$RC"; exit $RC; }
if [ -n "${STOP_AT:-}" ]; then ts "STOPPED after $STOP_AT; resume: FROM_DIR=$W FROM_STEP=<next step> (same node $(hostname))"; echo LINK_XO_STOPPED; exit 0; fi

# ---- full link finished: same collection as build_hw_short.sh ----
cp $NAME.xclbin vpp_link*.log $OUT/
cp *.xclbin.info $OUT/ 2>/dev/null || xclbinutil --info --input $NAME.xclbin > $OUT/xclbin.info 2>&1 || true
rsync -a _x/reports/ $OUT/reports/ || true
[ -n "$IMPL" ] && find $IMPL -maxdepth 1 \( -name "*util*routed*.rpt" -o -name "*util*placed*.rpt" -o -name "*timing_summary_routed.rpt" -o -name "prescale_*.rpt" \) -exec cp {} $OUT/impl/ \;
grep -A40 "Auto-frequency scaling completed" $IMPL/runme.log > $OUT/impl/autofreq.txt 2>/dev/null || true
find _x -name "*link_summary*" -exec cp {} $OUT/ \; 2>/dev/null || true
ts "BUILD_DONE total=$(( $(date +%s)-T0 ))s"
echo BUILD_DONE

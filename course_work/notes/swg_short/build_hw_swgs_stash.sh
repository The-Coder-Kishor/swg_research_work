# notes/swg_short/build_hw_swgs.sh (2026-11-15): copy of notes/short2/build_hw_short.sh for dphls_swg_short (kernel dir local_affine, prefix la, no -DFAST_DIFF). Use DPHLS=dphls_swg_short KERNEL=local_affine PREFIX=la TAG=swgs.
# notes/swg_short/build_hw_swgs_stash.sh (2026-11-21, notes/flow/FAST_FLOW.md): copy of notes/swg_short/build_hw_swgs.sh plus (a) the HLS .xo copied to builds/<name>/xo/ right after
#   compile, (b) optional IPCACHE_DIR=<persistent dir> -> v++ --remote_ip_cache (e.g. /home/$USER/.vpp_ipcache/u50_xdma5_202210). Otherwise identical.
#!/bin/bash
# notes/short2/build_hw_short.sh (2026-11-14): copy of scripts/build_hw_wf4.sh for dphls_short2 (single source short_top.cpp, FAST_IO/KB/TBOUT=3/DIFF fixed). Use DPHLS=dphls_short2 TAG=short.
# build_hw_wf4.sh (2026-11-11, notes/wf4): build_hw_rw.sh plus LINK_SLR="1:SLR0 2:SLR0 3:SLR1 4:SLR1" (slr= per CU in link.cfg)
#   and RW_PLACE_DIR=<directive> (place_design directive via --vivado.prop). From build_hw_rw.sh (2026-11-06): RW_SAVE_DCP=1 uses scripts/tcl/post_route_rw.tcl (keeps routed DCPs), RW_PBLOCK_TCL=<abs tcl> runs before opt_design (pblocks).
# Build DP-HLS global linear (or a follow-up kernel, see DPHLS/KERNEL/PREFIX below) for the U50 (runs inside an sbatch job via scripts/submit.sh).
# Usage: scripts/build_hw.sh <stage: hls|hw> <PE> <NB> <NK> <LEN> <SCHEME> [extra -D flags...]
#   SCHEME: perpe (DP-HLS default, per-PE 2-bit banks) | bin (binary-merged) | r3 (radix-3 merged)
#   (scheme -> -DTB_SCHEME=0/1/2; extra flags pass through to HLS, e.g. -DTB_WORD=72)
# Builds on node-local scratch; rsyncs xclbin + reports to builds/<name>/ in the repo.
set -eo pipefail
# XRT's xclbinutil (from the u50 env) needs boost 1.71, absent on RHEL compute nodes. v++ picks the
# xclbinutil under $XILINX_XRT, so compile jobs drop XRT entirely (they do not need it).
unset XILINX_XRT
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
STAGE=$1; PE=$2; NB=$3; NK=$4; L=$5; SCHEME=$6; shift 6; EXTRA="$*"
# Follow-up kernels: DPHLS=<source tree dir under repo> KERNEL=<kernels/ subdir> PREFIX=<build-name prefix>
DPHLS=${DPHLS:-dphls_swg_short}; KERNEL=${KERNEL:-local_affine}; PREFIX=${PREFIX:-la}
FREQ=${FREQ:-250}   # HLS clock target. Link: no --kernel_frequency (it makes 2025.1 implement the U50 kernel clock at 10 ns; see PORTING.md) -> platform 300 MHz target + auto-scaling
case $SCHEME in perpe) SDEF=0;; bin) SDEF=1;; r3) SDEF=2;; *) echo "bad scheme"; exit 2;; esac
NAME=${PREFIX}_${SCHEME}_pe${PE}_nb${NB}_nk${NK}_L${L}${TAG:+_$TAG}
PLAT=$PLATFORM_REPO_PATHS/xilinx_u50_gen3x16_xdma_5_202210_1/xilinx_u50_gen3x16_xdma_5_202210_1.xpfm
K=seq_align_multiple_static
# E7=1: traceback-to-HBM variant (dphls/src/align_tbhbm.cpp); TBCH = HBM channels shared by the N_B TB ports
[ "${E7:-0}" = "1" ] && K=seq_align_tbhbm
if [ -n "$RESUME_DIR" ]; then
  W=$RESUME_DIR; cd $W; OUT=$REPO/builds/$NAME; D=$W/src_snapshot; K=seq_align_multiple_static
  $REPO/scripts/xclbin_rescue.sh $W 2>&1 | tee vpp_link_resume.log
  t1=$(date +%s)
else
W=/scratch/$USER/tpack/${NAME}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W
OUT=$REPO/builds/$NAME; mkdir -p $OUT
cp -r $REPO/$DPHLS src_snapshot
( cd $REPO && git rev-parse HEAD; git status --porcelain $DPHLS ) > $OUT/git_rev.txt
D=$W/src_snapshot
DEFS="-DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DPE_NUM=$PE -DN_BLOCKS=$NB -DVPP_CLI -DFAST_IO -DFAST_KB -DFAST_KB_MAX=64 -DFAST_TBOUT=3 $EXTRA"
INC="-I$D/kernels/$KERNEL -I$D/include"
TOPSRC=$D/src/seq_align_multiple.cpp; [ "$K" = "seq_align_tbhbm" ] && TOPSRC=$D/src/align_tbhbm.cpp
SRCS="$D/src/short_top.cpp"
echo "NAME=$NAME STAGE=$STAGE FREQ=$FREQ DEFS=$DEFS" | tee $OUT/build_params.txt

t0=$(date +%s)
v++ -c -t hw --save-temps --platform $PLAT -k $K --hls.clock ${FREQ}000000:$K $DEFS $INC \
    --temp_dir _x --report_dir _x/reports --log_dir _x/logs -o $K.xo $SRCS 2>&1 | tee vpp_compile.log
t1=$(date +%s); echo "compile_seconds=$((t1-t0))" >> $OUT/build_params.txt
# stash (FAST_FLOW.md): keep the .xo on NFS so scripts/link_xo.sh can relink without HLS
mkdir -p $OUT/xo; cp -p $K.xo $OUT/xo/ && echo "$(date -Is) host=$(hostname -s) src=$W/$K.xo job=${SLURM_JOB_ID:-local} bytes=$(stat -c %s $K.xo) md5=$(md5sum < $K.xo | cut -c1-32) (build-time stash)" >> $OUT/xo/SOURCE.txt || true
# HLS reports
mkdir -p $OUT/hls; SYN=$(find _x -type d -path "*syn/report" | head -1); [ -n "$SYN" ] && cp -r $SYN/. $OUT/hls/; cp _x/reports/$K/hls_reports/*.rpt $OUT/hls/ 2>/dev/null || true
find _x -name "*_csynth.rpt" -o -name "csynth.rpt" | head -5 > $OUT/hls/_paths.txt || true
cp vpp_compile.log $OUT/ ; find _x -name "vitis_hls.log" -exec cp {} $OUT/hls/ \; || true
[ "$STAGE" = "hls" ] && { echo HLS_DONE; exit 0; }

# connectivity: CU k uses HBM[3k] (inputs), HBM[3k+1] (lengths/penalties), HBM[3k+2] (traceback out)
{
  echo "[connectivity]"; echo "nk=$K:$NK"
  for k in $(seq 0 $((NK-1))); do c=${K}_$((k+1)); b=$((3*k))
    echo "sp=$c.querys:HBM[$b]"; echo "sp=$c.references:HBM[$b]"
    echo "sp=$c.query_lengths:HBM[$((b+1))]"; echo "sp=$c.reference_lengths:HBM[$((b+1))]"; echo "sp=$c.penalties:HBM[$((b+1))]"
    echo "sp=$c.tb_is:HBM[$((b+2))]"; echo "sp=$c.tb_js:HBM[$((b+2))]"
    if [ "$K" = "seq_align_tbhbm" ]; then
      # E7 (NK=1 only): block i's TB port -> HBM[16 + (i % TBCH)]
      for i in $(seq 0 $((NB-1))); do echo "sp=$c.tb_hbm$i:HBM[$((16 + i % ${TBCH:-1}))]"; done
    else
      echo "sp=$c.tb_streams:HBM[$((b+2))]"
    fi
  done
  if [ -n "${LINK_SLR:-}" ]; then for cs in $LINK_SLR; do echo "slr=${K}_${cs%%:*}:${cs##*:}"; done; fi
} > link.cfg
cp link.cfg $OUT/
export PRESCALE_OUT=$OUT/impl; mkdir -p $PRESCALE_OUT
v++ -l -t hw --platform $PLAT --config link.cfg ${VPP_CLK:-} -j ${SLURM_CPUS_PER_TASK:-8} ${IPCACHE_DIR:+--remote_ip_cache $IPCACHE_DIR} \
    --vivado.prop run.impl_1.STEPS.ROUTE_DESIGN.TCL.POST=$REPO/scripts/tcl/${RW_POST_TCL:-post_route.tcl} ${RW_PBLOCK_TCL:+--vivado.prop run.impl_1.STEPS.OPT_DESIGN.TCL.PRE=$RW_PBLOCK_TCL} ${RW_PLACE_DIR:+--vivado.prop run.impl_1.STEPS.PLACE_DESIGN.ARGS.DIRECTIVE=$RW_PLACE_DIR} \
    --temp_dir _x --report_dir _x/reports --log_dir _x/logs -o $NAME.xclbin $K.xo 2>&1 | tee vpp_link.log
t2=$(date +%s); echo "link_seconds=$((t2-t1))" >> $OUT/build_params.txt
fi  # RESUME_DIR
cp $NAME.xclbin vpp_link*.log $OUT/
cp *.xclbin.info $OUT/ 2>/dev/null || xclbinutil --info --input $NAME.xclbin > $OUT/xclbin.info 2>&1 || true
mkdir -p $OUT/impl; rsync -a _x/reports/ $OUT/reports/ || true
IMPL=$(find _x -type d -path "*prj.runs/impl_1" | head -1)
[ -n "$IMPL" ] && find $IMPL -maxdepth 1 \( -name "*util*routed*.rpt" -o -name "*util*placed*.rpt" -o -name "*timing_summary_routed.rpt" -o -name "*power*routed*.rpt" -o -name "prescale_*.rpt" \) -exec cp {} $OUT/impl/ \;
grep -A40 "Auto-frequency scaling completed" $IMPL/runme.log > $OUT/impl/autofreq.txt 2>/dev/null || true
find _x -name "*link_summary*" -exec cp {} $OUT/ \; 2>/dev/null || true
echo BUILD_DONE

#!/bin/bash
# Stock DP-HLS local affine (SWG) at L=256 on the U50: the measured baseline for the paper (2026-12-10).
# Usage: PE=64 NB=8 NK=4 sbatch slurm/build_dphls_stock.sh
# Tree course_work/dphls_stock_la (upstream kernel, TB_SCHEME=0 per-PE banks, no course cuts). HLS target 250 MHz as the
# course stock builds; link at the platform default (300 MHz target + auto-scaling). Toolchain/platform as slurm/build.sh.
#SBATCH -J dphls_stock
#SBATCH --cpus-per-task=8
#SBATCH --mem=64G
#SBATCH --time=24:00:00
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"
_PE=${PE:?PE}; _NB=${NB:?NB}; _NK=${NK:?NK}; _FREQ=${FREQ:-250}
. ./config.sh; toolchain   # config.sh presets set NB/NK/FREQ (job 147312 got NB4 NK6 from preset tcups): restore ours
PE=$_PE; NB=$_NB; NK=$_NK; FREQ=$_FREQ
: "${U50_PLATFORM_REPO:=$REPO/platforms}"
unset XILINX_XRT
L=${L:-256}; K=seq_align_multiple_static
NAME=la_stock_pe${PE}_nb${NB}_nk${NK}_L${L}
PLAT=$U50_PLATFORM_REPO/$U50_PLATFORM/$U50_PLATFORM.xpfm
OUT=$REPO/builds/$NAME; mkdir -p $OUT
W=$SCRATCH/build_${NAME}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W
cp -r $REPO/course_work/dphls_stock_la src; D=$W/src
( cd $REPO; git rev-parse HEAD ) > $OUT/git_rev.txt
DEFS="-DMAX_QUERY_LENGTH=$L -DMAX_REFERENCE_LENGTH=$L -DPE_NUM=$PE -DN_BLOCKS=$NB -DVPP_CLI -DU50_BUNDLES -DTB_SCHEME=0"
echo "NAME=$NAME FREQ=$FREQ NK=$NK DEFS=$DEFS" | tee $OUT/build_params.txt
SRCS="$D/src/seq_align_multiple.cpp $D/src/align.cpp $D/src/utils.cpp $D/src/traceback.cpp $D/src/pe.cpp $D/kernels/local_affine/kernel_local_affine.cpp"
t0=$(date +%s)
v++ -c -t hw --save-temps --platform $PLAT -k $K --hls.clock ${FREQ}000000:$K $DEFS -I$D/kernels/local_affine -I$D/include \
  --temp_dir _x --report_dir _x/reports --log_dir _x/logs -o $K.xo $SRCS 2>&1 | tee vpp_compile.log
t1=$(date +%s); echo "compile_seconds=$((t1-t0))" >> $OUT/build_params.txt
mkdir -p $OUT/hls; cp _x/reports/$K/hls_reports/*.rpt $OUT/hls/ 2>/dev/null || true
{ echo "[connectivity]"; echo "nk=$K:$NK"
  for k in $(seq 0 $((NK-1))); do c=${K}_$((k+1)); b=$((3*k))
    echo "sp=$c.querys:HBM[$b]"; echo "sp=$c.references:HBM[$b]"
    echo "sp=$c.query_lengths:HBM[$((b+1))]"; echo "sp=$c.reference_lengths:HBM[$((b+1))]"; echo "sp=$c.penalties:HBM[$((b+1))]"
    echo "sp=$c.tb_is:HBM[$((b+2))]"; echo "sp=$c.tb_js:HBM[$((b+2))]"; echo "sp=$c.tb_streams:HBM[$((b+2))]"; done; } > link.cfg
cp link.cfg $OUT/
v++ -l -t hw --platform $PLAT --config link.cfg -j ${SLURM_CPUS_PER_TASK:-8} \
  --temp_dir _x --report_dir _x/reports --log_dir _x/logs -o $NAME.xclbin $K.xo 2>&1 | tee vpp_link.log
t2=$(date +%s); echo "link_seconds=$((t2-t1))" >> $OUT/build_params.txt
cp $NAME.xclbin vpp_*.log $OUT/; cp *.xclbin.info $OUT/ 2>/dev/null || true
IMPL=$(find _x -type d -path "*prj.runs/impl_1" | head -1)
[ -n "$IMPL" ] && find $IMPL -maxdepth 1 \( -name "*util*routed*.rpt" -o -name "*timing_summary_routed.rpt" -o -name "*power*routed*.rpt" \) -exec cp {} $OUT/ \;
grep -A30 "Auto-frequency scaling completed" $IMPL/runme.log > $OUT/autofreq.txt 2>/dev/null || true
echo BUILD_DONE

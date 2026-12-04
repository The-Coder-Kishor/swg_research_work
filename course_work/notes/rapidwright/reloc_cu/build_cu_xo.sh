#!/bin/bash
# build_cu_xo.sh (2026-11-14, notes/rapidwright/RELOC_CU.md): v++ LINK ONLY of a prebuilt kernel .xo (no HLS compile),
# for the relocatable-CU experiments. Derived from scripts/build_hw_wf4.sh.
# Usage (inside sbatch scripts/submit.sh): NAME=<build name> XO=<abs .xo> SRC_BUILD=<build whose build_params DEFS apply>
#   NK=<CUs> [IPCACHE_TAR=<abs tar of a .ipcache dir to pre-seed>] [PBLOCK_TCL=<abs>] [POST_TCL=<abs>] [RW_SAVE_DCP=1]
#   [PLACE_DIR=<directive>] bash notes/rapidwright/reloc_cu/build_cu_xo.sh
set -eo pipefail
unset XILINX_XRT
REPO=/home/aditya.shankar/genomic_ternary_packing_idea
: ${NAME:?} ${XO:?} ${SRC_BUILD:?} ${NK:?}
PLAT=$PLATFORM_REPO_PATHS/xilinx_u50_gen3x16_xdma_5_202210_1/xilinx_u50_gen3x16_xdma_5_202210_1.xpfm
K=seq_align_multiple_static
POST_TCL=${POST_TCL:-$REPO/notes/rapidwright/reloc_cu/post_route_reloc.tcl}
W=/scratch/$USER/tpack/${NAME}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W
OUT=$REPO/builds/$NAME; mkdir -p $OUT
cp $XO $K.xo
[ -n "${IPCACHE_TAR:-}" ] && tar xf $IPCACHE_TAR
# build_params: same DEFS line as the source build (run_hw_gl_ev.sh greps it for LONG_TILE / FAST_IO), new NAME
sed -E "1s/^NAME=[^ ]+/NAME=$NAME/" $REPO/builds/$SRC_BUILD/build_params.txt | head -1 > $OUT/build_params.txt
echo "XO=$XO SRC_BUILD=$SRC_BUILD NK=$NK PBLOCK_TCL=${PBLOCK_TCL:-} POST_TCL=$POST_TCL RW_SAVE_DCP=${RW_SAVE_DCP:-} PLACE_DIR=${PLACE_DIR:-} IPCACHE_TAR=${IPCACHE_TAR:-}" >> $OUT/build_params.txt
cp $REPO/builds/$SRC_BUILD/git_rev.txt $OUT/ 2>/dev/null || true
{
  echo "[connectivity]"; echo "nk=$K:$NK"
  for k in $(seq 0 $((NK-1))); do c=${K}_$((k+1)); b=$((3*k))
    echo "sp=$c.querys:HBM[$b]"; echo "sp=$c.references:HBM[$b]"
    echo "sp=$c.query_lengths:HBM[$((b+1))]"; echo "sp=$c.reference_lengths:HBM[$((b+1))]"; echo "sp=$c.penalties:HBM[$((b+1))]"
    echo "sp=$c.tb_is:HBM[$((b+2))]"; echo "sp=$c.tb_js:HBM[$((b+2))]"; echo "sp=$c.tb_streams:HBM[$((b+2))]"
  done
  if [ -n "${LINK_SLR:-}" ]; then for cs in $LINK_SLR; do echo "slr=${K}_${cs%%:*}:${cs##*:}"; done; fi
} > link.cfg
cp link.cfg $OUT/
export PRESCALE_OUT=$OUT/impl; mkdir -p $PRESCALE_OUT
export RW_SAVE_DCP
t1=$(date +%s)
v++ -l -t hw --platform $PLAT --config link.cfg ${VPP_CLK:-} -j ${SLURM_CPUS_PER_TASK:-8} \
    --vivado.prop run.impl_1.STEPS.ROUTE_DESIGN.TCL.POST=$POST_TCL ${PBLOCK_TCL:+--vivado.prop run.impl_1.STEPS.OPT_DESIGN.TCL.PRE=$PBLOCK_TCL} ${PLACE_DIR:+--vivado.prop run.impl_1.STEPS.PLACE_DESIGN.ARGS.DIRECTIVE=$PLACE_DIR} \
    --temp_dir _x --report_dir _x/reports --log_dir _x/logs -o $NAME.xclbin $K.xo 2>&1 | tee vpp_link.log
t2=$(date +%s); echo "link_seconds=$((t2-t1))" >> $OUT/build_params.txt
cp $NAME.xclbin vpp_link*.log $OUT/
cp *.xclbin.info $OUT/ 2>/dev/null || xclbinutil --info --input $NAME.xclbin > $OUT/xclbin.info 2>&1 || true
rsync -a _x/reports/ $OUT/reports/ || true
IMPL=$(find _x -type d -path "*prj.runs/impl_1" | head -1)
[ -n "$IMPL" ] && find $IMPL -maxdepth 1 \( -name "*util*routed*.rpt" -o -name "*timing_summary_routed.rpt" -o -name "prescale_*.rpt" \) -exec cp {} $OUT/impl/ \;
grep -A40 "Auto-frequency scaling completed" $IMPL/runme.log > $OUT/impl/autofreq.txt 2>/dev/null || true
find _x -name "*link_summary*" -exec cp {} $OUT/ \; 2>/dev/null || true
echo BUILD_DONE

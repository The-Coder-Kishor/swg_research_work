#!/bin/bash
# Full hardware build (v++ compile + link + place & route, 6-12 h) -> builds/<BUILD_NAME>/ and a self-contained
# bundle dist/<BUILD_NAME>.tar.gz to copy to the card server. Usage: PRESET=<p> sbatch slurm/build.sh [hls|hw]
# Env: XO=<path.xo> reuse a compiled kernel (skip v++ -c). VITIS_SETTINGS=<settings64.sh>: whole build on another Vitis
# (e.g. /home/Xilinx/Vitis_2023_1/Vitis/2023.1/settings64.sh with the stock platform). Default: 2025.1 (u50) with the
# patched platform copy from tools/make_u50_platform_2025.sh (2025.1 cannot decrypt the stock platform's 2019.1-encrypted
# clk_metadata_adapter; the copy uses AMD's plain-text version of that wire). U50_PLATFORM_REPO overrides the platform repo.
# VPP_LINK_EXTRA='<v++ -l options>': extra link options (e.g. impl directives for relink experiments).
# LINK_FREQ=<MHz>: --clock.defaultFreqHz. Only sets the CU's ap_clk FREQ_HZ attribute: placement and routing still
# target the platform's 300 MHz (probe 147175: is_user_set false, freq 300). Do not use it to raise the clock.
# KCLK=<MHz>: real kernel clock target. --kernel_frequency 0:<MHz> (is_user_set true; the auto-scaler then caps at
# <MHz> instead of 300) + OPT_DESIGN pre-hook tcl/kclk_override.tcl.in, which fixes the constraint Vitis writes at
# 100 MHz (F3c). The xclbin gets min(<MHz>, routed ceiling), so it stays timing-closed.
# CARD WARNING: the DATA clock (id 0) crashes on the U50 above 300 MHz (K1-K4; sweep 305-320 on K3), so KCLK > 300
# builds route but do not run. Clock id 1 cannot be given to a CU (cfgen 83-2244: only fixed clock {2} can be a reference).
# FLOORPLAN=<name>: PLACE_DESIGN pre-hook tcl/floorplan_<name>.tcl (e.g. cu: one pblock per CU; hbp: hard-block
# placement file HBP_LOCS=<locs.tcl> from tools/hbp_place.py).
#SBATCH -J swg_build
#SBATCH --cpus-per-task=8
#SBATCH --mem=64G
#SBATCH --time=24:00:00
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"; . ./config.sh; toolchain
: "${HLS_PRE_TCL=$REPO/tcl/hls_pre_chip.tcl}"   # m_axi buffers -> URAM (BRAM fit, see tcl); "" = HLS default
if [ -n "${VITIS_SETTINGS:-}" ]; then source $VITIS_SETTINGS; else   # 2025.1: patched platform copy
  : "${U50_PLATFORM_REPO:=$REPO/platforms}"
  [ -s $U50_PLATFORM_REPO/$U50_PLATFORM/hw/hw.xsa ] || bash $REPO/tools/make_u50_platform_2025.sh
fi
echo "[build] $(v++ --version 2>&1 | grep -m1 -oE 'v20[0-9.]+ .*') on $(hostname)"
unset XILINX_XRT   # v++ would pick XRT's xclbinutil, which needs a boost missing on compute nodes
STAGE=${1:-hw}; K=$KERNEL_NAME
PLAT=${U50_PLATFORM_REPO:-$PLATFORM_REPO_PATHS}/$U50_PLATFORM/$U50_PLATFORM.xpfm
echo "[build] platform $PLAT"
OUT=$REPO/builds/$BUILD_NAME; mkdir -p $OUT
W=$SCRATCH/build_${BUILD_NAME}_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W
cp -r $REPO/designs/$DESIGN src; D=$W/src
( cd $REPO; git rev-parse HEAD 2>/dev/null; git status --porcelain designs/$DESIGN 2>/dev/null ) > $OUT/git_rev.txt || true
DEFS_B="${DEFS//$REPO\/designs\/$DESIGN/$D}"; INCS_B="-I$D/kernels/local_affine -I$D/include"
echo "PRESET=$PRESET DESIGN=$DESIGN NB=$NB NK=$NK PE=$PE L=$L FREQ=$FREQ FIXED_SC='${FIXED_SC:-}' FLOORPLAN=${FLOORPLAN:-} LINK_FREQ=${LINK_FREQ:-} KCLK=${KCLK:-} VPP_LINK_EXTRA='${VPP_LINK_EXTRA:-}' DEFS=$DEFS_B" | tee $OUT/build_params.txt

t0=$(date +%s)
if [ -n "${XO:-}" ]; then cp $XO $K.xo; echo "reused XO=$XO" | tee -a $OUT/build_params.txt; else
v++ -c -t hw --save-temps --platform $PLAT -k $K --hls.clock ${FREQ}000000:$K ${HLS_PRE_TCL:+--hls.pre_tcl $HLS_PRE_TCL} $DEFS_B $INCS_B \
    --temp_dir _x --report_dir _x/reports --log_dir _x/logs -o $K.xo $D/src/short_top.cpp 2>&1 | tee vpp_compile.log
echo "compile_seconds=$(( $(date +%s) - t0 ))" >> $OUT/build_params.txt
mkdir -p $OUT/hls; cp _x/reports/$K/hls_reports/*.rpt $OUT/hls/ 2>/dev/null || true; cp vpp_compile.log $OUT/; cp $K.xo $OUT/
fi
[ "$STAGE" = hls ] && { echo HLS_DONE; exit 0; }

# Connectivity: CU k -> HBM[3k] seqs, HBM[3k+1] lengths/penalties, HBM[3k+2] traceback out.
# CUs alternate SLR0/SLR1 so both dies fill evenly (HBM sits on SLR0; SLR1 CUs cross one SLL boundary).
# HBMMAP=compact: every CU uses HBM[0..2] (2 memory controllers instead of 2 per 2 CUs; PLAN_1p5T idea 2, power).
# Mixed CUs (PLAN_1p5T idea 1): XO2=<second kernel .xo> K2=<its kernel name> NK2=<its CU count>; global CU index g
# continues across both kernels for the HBM bank and the SLR alternation.
cus() { # <kernel> <count> <first global index>
  local kn=$1 n=$2 g0=$3 k c b rb g
  echo "nk=$kn:$n"
  for k in $(seq 0 $((n-1))); do c=${kn}_$((k+1)); g=$((g0 + k)); b=$((3*g))
    # FLOORPLAN=cu puts CUs 3, 4 in the right half (tcl/floorplan_cu.tcl): use HBM ports 16+ there (right half of the HBM row)
    [ "${FLOORPLAN:-}" = cu ] && [ $(( (g / 2) % 2 )) = 1 ] && b=$((16 + 3 * (g - 2)))
    [ "${HBMMAP:-}" = compact ] && b=0
    # references go with their m_axi bundle: gmem3 (own port) shares bank b with querys; gmem1 (v4_rm) shares b+1
    rb=$b; grep -q "port = references bundle = gmem1" $D/src/short_top.cpp && rb=$((b+1))
    echo "sp=$c.querys:HBM[$b]"; echo "sp=$c.references:HBM[$rb]"
    echo "sp=$c.query_lengths:HBM[$((b+1))]"; echo "sp=$c.reference_lengths:HBM[$((b+1))]"; echo "sp=$c.penalties:HBM[$((b+1))]"
    echo "sp=$c.tb_is:HBM[$((b+2))]"; echo "sp=$c.tb_js:HBM[$((b+2))]"; echo "sp=$c.tb_streams:HBM[$((b+2))]"
    echo "slr=$c:SLR$((g % 2))"
  done
}
{ echo "[connectivity]"; cus $K $NK 0; if [ -n "${XO2:-}" ]; then cus ${K2:?K2} ${NK2:?NK2} $NK; fi; } > link.cfg
if [ -n "${XO2:-}" ]; then cp $XO2 ${K2}.xo; echo "XO2=$XO2 K2=$K2 NK2=$NK2" | tee -a $OUT/build_params.txt; fi
if [ -n "${HBMMAP:-}" ]; then echo "HBMMAP=$HBMMAP" | tee -a $OUT/build_params.txt; fi
cp link.cfg $OUT/
export PRESCALE_OUT=$OUT/impl; mkdir -p $PRESCALE_OUT
[ -n "${KCLK:-}" ] && sed "s/@KCLK@/$KCLK/;s/@KCLK_ID@/0/" $REPO/tcl/kclk_override.tcl.in > $W/kclk_override.tcl
v++ -l -t hw --platform $PLAT --config link.cfg -j ${SLURM_CPUS_PER_TASK:-8} \
    --vivado.prop run.impl_1.STEPS.ROUTE_DESIGN.TCL.POST=$REPO/tcl/post_route_short3.tcl \
    ${PLACE:+--vivado.prop run.impl_1.STEPS.PLACE_DESIGN.ARGS.DIRECTIVE=$PLACE} \
    ${FLOORPLAN:+--vivado.prop run.impl_1.STEPS.PLACE_DESIGN.TCL.PRE=$REPO/tcl/floorplan_$FLOORPLAN.tcl} \
    ${LINK_FREQ:+--clock.defaultFreqHz ${LINK_FREQ}000000} \
    ${KCLK:+--kernel_frequency 0:$KCLK --vivado.prop run.impl_1.STEPS.OPT_DESIGN.TCL.PRE=$W/kclk_override.tcl} \
    ${VPP_LINK_EXTRA:-} \
    --temp_dir _x --report_dir _x/reports --log_dir _x/logs -o $BUILD_NAME.xclbin $K.xo ${XO2:+${K2}.xo} 2>&1 | tee vpp_link.log
echo "link_seconds=$(( $(date +%s) - t0 ))" >> $OUT/build_params.txt
cp $BUILD_NAME.xclbin vpp_link.log $OUT/; cp *.xclbin.info $OUT/ 2>/dev/null || true
rsync -a _x/reports/ $OUT/reports/ || true
{ grep -iE "kernel.*freq|Achieved" vpp_link.log || echo "kernel clock met: no auto-scaling"; } | tail -3 | tee $OUT/freq.txt   # grep finds nothing when timing is met

# Bundle for the card server: xclbin + host source + headers + oracle + run script. No shared FS needed.
B=$REPO/dist/$BUILD_NAME; rm -rf $B; mkdir -p $B/include $B/tools
cp $OUT/$BUILD_NAME.xclbin $B/; cp $REPO/host/host_la_evloop_short.cpp $B/; cp -r $REPO/designs/$DESIGN/include/. $B/include/
cp $REPO/designs/$DESIGN/kernels/local_affine/*.h $B/include/; cp $REPO/tools/*.py $B/tools/; cp $REPO/run/run_perf.sh $B/
echo "DESIGN=$DESIGN NB=$NB NK=$NK PE=$PE L=$L FIXED_SC=\"${FIXED_SC:-}\" K=$K${XO2:+ K2=$K2 NB2=${NB2:?NB2} NK2=$NK2}" > $B/bundle.env
tar -C $REPO/dist -czf $REPO/dist/$BUILD_NAME.tar.gz $BUILD_NAME
cd /; rm -rf $W; echo "BUILD_DONE bundle=$REPO/dist/$BUILD_NAME.tar.gz"

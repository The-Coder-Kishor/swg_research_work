#!/bin/bash
# Hard-block placement on the full chip, chained after a relink that saved its routed checkpoint (SAVE_DCP=1):
#   bash run/hbp_chain.sh <source_build_name> <preset> <new_build_name>
# 1. wait for builds/<source>/impl/routed.dcp; 2. export (tcl/hbp_export.tcl); 3. tools/hbp_place.py --mode chip;
# 4a. test bench on that DCP: control vs hbp (tcl/hbp_run.tcl); 4b. v++ relink of the source XO with FLOORPLAN=hbp,
#     then RapidWright + card run (run/build_rw_card.sh). Logs: logs/hbp_chain_<new>.log
# env: HBP_BENCH=0 skips 4a; HBP_VLE sets the relink's VPP_LINK_EXTRA instead of the source's
set -eo pipefail
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); cd $REPO
SRC=${1:?source build}; P=${2:?preset}; NEW=${3:?new build name}
DCP=$REPO/builds/$SRC/impl/routed.dcp; E=$REPO/out/hbp/${SRC}_exp
echo "[hbp] $(date -Is) waiting for $DCP"
until [ -s $DCP ] && ! lsof $DCP >/dev/null 2>&1 && [ $(( $(date +%s) - $(stat -c %Y $DCP) )) -gt 300 ]; do sleep 300; done
if [ -s $E/sites.tsv ] && [ -s $E/cells.tsv ]; then echo "[hbp] export exists in $E (reused)"; else
J=$(sbatch --parsable --time=02:00:00 -J hbp_exp --export=ALL,TCL=$REPO/tcl/hbp_export.tcl,TCL_ARGS="$DCP $E" slurm/vivado_tcl.sh)
echo "[hbp] export job $J"; while squeue -h -j $J | grep -q .; do sleep 60; done
grep -q HBP_EXPORT_DONE logs/hbp_exp-$J.out || { echo "[hbp] EXPORT_FAIL"; exit 2; }  # -J sets the log name (%x-%j)
fi
python3 tools/hbp_place.py $E $E/locs.tcl --mode chip | tee $E/place.log
[ "${HBP_BENCH:-1}" = 1 ] && for v in ctrl hbp; do L=none; [ $v = hbp ] && L=$E/locs.tcl
  T=$(sbatch --parsable --time=16:00:00 -c 8 --mem=120G -J hbp_chip_$v \
      --export=ALL,TCL=$REPO/tcl/hbp_run.tcl,TCL_ARGS="$DCP $REPO/out/hbp/${SRC}_run_$v $L" slurm/vivado_tcl.sh)
  echo "[hbp] test bench $v job $T"; done
# the source's kernel (a relink reused another build's XO: take it from build_params.txt) and its link settings, so
# the hard-block placement is the only difference from the source build
BP=$REPO/builds/$SRC/build_params.txt
XO=$(sed -n 's/^reused XO=//p' $BP | head -1); [ -n "$XO" ] || XO=$REPO/builds/$SRC/seq_align_multiple_static.xo
[ -s "$XO" ] || { echo "[hbp] no XO ($XO)"; exit 3; }
VLE=${HBP_VLE:-$(sed -n "s/.* VPP_LINK_EXTRA='\([^']*\)'.*/\1/p" $BP | head -1)}  # HBP_VLE overrides
echo "[hbp] XO=$XO VPP_LINK_EXTRA='$VLE'"
B=$(env -u BUILD_NAME XO=$XO BUILD_NAME=$NEW SAVE_DCP=1 FLOORPLAN=hbp HBP_LOCS=$E/locs.tcl VPP_LINK_EXTRA="$VLE" bash slurm/submit.sh $P build | head -1)
echo "[hbp] relink $NEW job $B"
bash run/build_rw_card.sh $NEW $B

#!/usr/bin/env bash
#SBATCH -J nw13
#SBATCH -p debug
#SBATCH --nodes=1
#SBATCH --ntasks=1
#SBATCH --cpus-per-task=8
#SBATCH --mem=64G
#SBATCH --time=09:00:00
#SBATCH --exclude=node05
#SBATCH -o /home/cs2401.02/uram/nw13/link/logs/nw13-%j.log
# NW build (P=50, 256-bit input, drain overlap, fast walker). Standard flow; stops and cleans its own build tree only if quota reaches 18.5 GB.
# env from the submitter: NA, NBRAM, FREQ, KMUL, KDIV
ROOT=/home/cs2401.02/uram/nw13
export TAG=${TAG:-_nw} KMUL=${KMUL:-7} KDIV=${KDIV:-2} NA=${NA:?} NBRAM=${NBRAM:-6}
FREQ=${FREQ:-350}
export VPP_EXTRA="--vivado.prop run.impl_1.STEPS.OPT_DESIGN.TCL.PRE=$ROOT/link/kclk.tcl"
OUT=$ROOT/out/nw${NA}_f${FREQ}${TAG}
BUILD=$ROOT/link/build/hw_nw${NA}_f${FREQ}${TAG}
PACKD=$ROOT/rtl/pack_nw${NA}_f${FREQ}${TAG}
mkdir -p "$OUT"
setsid bash $ROOT/link/nw_job.sh $NA $FREQ &
P=$!
R=""
while kill -0 $P 2>/dev/null; do
  U=$(quota -w 2>/dev/null | awk '/sdb1/{gsub(/\*/,"",$2); print int($2/1024)}')
  if [ -n "$U" ] && [ "$U" -ge 18500 ]; then R="quota_${U}M"; break; fi
  sleep 30
done
if [ -n "$R" ]; then
  echo "$R" > "$OUT/STOP_REASON"
  cp "$BUILD/_x/link/vivado/vpl/prj/prj.runs/impl_1/runme.log" "$OUT/runme.log" 2>/dev/null
  pkill -TERM -s $P 2>/dev/null; sleep 15; pkill -KILL -s $P 2>/dev/null; sleep 5
  rm -rf "$BUILD" "$PACKD" "$OUT/.tmp" "$ROOT/link/.Xil" "$ROOT/rtl/.Xil"
  echo "NW13_STOPPED $R"
else
  wait $P
  echo "NW13_JOB_ENDED rc=$?"
fi
quota -s | tail -1

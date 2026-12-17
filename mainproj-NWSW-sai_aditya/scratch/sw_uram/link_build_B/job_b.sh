#!/usr/bin/env bash
#SBATCH -J sw13_b140
#SBATCH -p debug
#SBATCH --nodes=1
#SBATCH --ntasks=1
#SBATCH --cpus-per-task=8
#SBATCH --mem=64G
#SBATCH --time=09:00:00
#SBATCH --exclude=node05
#SBATCH -o /home/cs2401.02/uram/sw13/link/logs/sw13_b140-%j.log
# Real rtl_v12 build (136 arrays, 8 BRAM). Runs the standard flow; stops and cleans its own build tree only if quota reaches 18.5 GB.
ROOT=/home/cs2401.02/uram/sw13
export TAG=_b KMUL=10 KDIV=3 NA=140 NBRAM=8
export VPP_EXTRA="--vivado.prop run.impl_1.STEPS.OPT_DESIGN.TCL.PRE=$ROOT/link/kclk.tcl"
OUT=$ROOT/out/a140_f333_b
BUILD=$ROOT/link/build/hw_a140_f333_b
PACKD=$ROOT/rtl/pack_a140_f333_b
mkdir -p "$OUT"
setsid bash $ROOT/link/sw_job.sh 140 333 &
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
  echo "SW13b_STOPPED $R"
else
  wait $P
  echo "SW13b_JOB_ENDED rc=$?"
fi
quota -s | tail -1

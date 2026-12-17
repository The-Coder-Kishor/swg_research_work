#!/usr/bin/env bash
#SBATCH -J swstub120
#SBATCH -p debug
#SBATCH --nodes=1
#SBATCH --ntasks=1
#SBATCH --cpus-per-task=8
#SBATCH --mem=64G
#SBATCH --time=09:00:00
#SBATCH --exclude=node05
#SBATCH -o /home/cs2401.02/uram/swstub/link/logs/stub120-%j.log
# Timing-only stub build. Stops after the post-route hook (no bitstream), or if quota passes 18.5 GB.
ROOT=/home/cs2401.02/uram/swstub
export TAG=_stub KMUL=10 KDIV=3
export VPP_EXTRA="--vivado.prop run.impl_1.STEPS.OPT_DESIGN.TCL.PRE=$ROOT/link/kclk.tcl"
OUT=$ROOT/out/a120_f333_stub
BUILD=$ROOT/link/build/hw_a120_f333_stub
PACKD=$ROOT/rtl/pack_a120_f333_stub
mkdir -p "$OUT/diag"
rm -f "$OUT/diag/ROUTED_DONE" "$OUT/STOP_REASON"
setsid bash $ROOT/link/sw_job.sh 120 333 &
P=$!
R=""
while kill -0 $P 2>/dev/null; do
  if [ -f "$OUT/diag/ROUTED_DONE" ]; then R=routed; break; fi
  U=$(quota -w 2>/dev/null | awk '/sdb1/{gsub(/\*/,"",$2); print int($2/1024)}')
  if [ -n "$U" ] && [ "$U" -ge 18500 ]; then R="quota_${U}M"; break; fi
  sleep 30
done
if [ -n "$R" ]; then
  echo "$R" > "$OUT/STOP_REASON"
  cp "$BUILD/_x/link/vivado/vpl/prj/prj.runs/impl_1/runme.log" "$OUT/runme.log" 2>/dev/null
  pkill -TERM -s $P 2>/dev/null; sleep 15; pkill -KILL -s $P 2>/dev/null; sleep 5
  rm -rf "$BUILD" "$PACKD" "$OUT/.tmp" "$ROOT/link/.Xil" "$ROOT/rtl/.Xil"
  echo "STUB_STOPPED $R"
else
  wait $P
  echo "STUB_JOB_ENDED_WITHOUT_MARKER"
fi
quota -s | tail -1

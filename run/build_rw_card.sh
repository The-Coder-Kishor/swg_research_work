#!/bin/bash
# Pipeline after a chip build: wait for the build job, RapidWright analysis of its routed chip DCP (sbatch slurm/rw.sh),
# then the on-device run on the node08 U50 (run/card_run.sh). Usage: bash run/build_rw_card.sh <build_name> <build_jobid>
# (the build must have been submitted with SAVE_DCP=1 so builds/<b>/impl/routed.dcp + routed.edf exist).
set -o pipefail
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd); cd $REPO
NAME=${1:?build name}; JOB=${2:?build job id}; B=$REPO/builds/$NAME
echo "[pipe] $(date -Is) waiting for build $JOB ($NAME)"
while squeue -h -j $JOB 2>/dev/null | grep -q .; do sleep 600; done
grep -qs "BUILD_DONE" logs/swg_build-$JOB.out || { echo "[pipe] BUILD_FAIL"; tail -n 30 logs/swg_build-$JOB.out; exit 2; }
echo "[pipe] $(date -Is) BUILD_DONE  freq: $(tr '\n' ' ' < $B/freq.txt)"
if [ -s $B/impl/routed.dcp ]; then
  RJ=$(DCP=$B/impl/routed.dcp RW_OUT=$REPO/out/rw/${NAME}_chip sbatch --parsable --export=ALL slurm/rw.sh)
  echo "[pipe] RapidWright job $RJ"
  while squeue -h -j $RJ 2>/dev/null | grep -q .; do sleep 120; done
  grep -q RW_DONE logs/swg_rw-$RJ.out && echo "[pipe] RW_DONE out/rw/${NAME}_chip/rw_report.txt" \
    || { echo "[pipe] RW_FAIL (continuing to the card run)"; tail -n 15 logs/swg_rw-$RJ.out | cut -c1-200; }
else
  echo "[pipe] no routed.dcp in $B/impl (skipping RapidWright)"
fi
[ "${CARD:-1}" = 1 ] && bash run/card_run.sh $NAME || echo "[pipe] CARD=0: card run skipped (run it by hand, guarded)"

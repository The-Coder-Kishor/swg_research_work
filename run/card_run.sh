#!/bin/bash
# Run a finished build on the U50 in node08 (the only node with the cards), from the login node:
#   bash run/card_run.sh <build_name> [build_jobid]   # with a job id: wait for that slurm build, require BUILD_DONE
# Unpacks dist/<build>.tar.gz into results/card/<build>/ (/home is shared over NFS), then over ssh: `u50` env, the U50
# selected by BDF (node08 also has a VCK5000: never by index), run/card_remote.sh -> run_perf.sh (one card run at a
# time, flock). Env passed through: N REPS KB KBBAL QUICK POWER PEN PMAX I12MAX TMAX (guard limits) NKRUN (run only the first NKRUN CUs, diagnostic). Results: results/card/<build>/run/*.json, card.log.
set -eo pipefail
REPO=$(cd "$(dirname "$(readlink -f "$0")")/.." && pwd)
NAME=${1:?usage: card_run.sh <build_name> [build_jobid]}; JOB=${2:-}
CARD_HOST=${CARD_HOST:-node08}
U50_BDF=${U50_BDF:-0000:02:00.1}   # xbutil examine on node08: [0000:02:00.1] xilinx_u50_gen3x16_xdma_base_5
TGZ=$REPO/dist/$NAME.tar.gz
if [ -n "$JOB" ]; then
  echo "[card] waiting for build job $JOB"
  while squeue -h -j $JOB 2>/dev/null | grep -q .; do sleep 600; done
  grep -qs "BUILD_DONE bundle=$TGZ" $REPO/logs/swg_build-$JOB.out || { echo "[card] build $JOB did not finish:"; tail -n 20 $REPO/logs/swg_build-$JOB.out; exit 2; }
fi
[ -s "$TGZ" ] || { echo "[card] missing bundle $TGZ"; exit 3; }
R=$REPO/results/card/$NAME; mkdir -p $R; tar -C $R/.. -xzf $TGZ
cp $REPO/run/run_perf.sh $R/run_perf.sh   # current runner (bundles made before a fix keep working)
[ -n "${STAGGER:-}" ] && cp $REPO/host/host_la_evloop_short.cpp $R/host_la_evloop_short.cpp   # STAGGER needs the current host source
ENVS=""; for v in N REPS KB KBBAL QUICK POWER PEN PMAX I12MAX TMAX VINTMAX NKRUN STAGGER; do [ -n "${!v:-}" ] && ENVS="$ENVS $v=\"${!v}\""; done
echo "[card] $(date -Is) $NAME on $CARD_HOST U50 $U50_BDF$ENVS" | tee $R/card.log
ssh -o BatchMode=yes $CARD_HOST "bash -ic 'u50 >/dev/null 2>&1; env $ENVS bash $REPO/run/card_remote.sh $R $U50_BDF'" 2>&1 \
  | grep -vE "cannot set terminal process group|no job control" | tee -a $R/card.log
grep -q "^tput " $R/card.log && echo "[card] CARD_DONE $R/card.log" || { echo "[card] CARD_FAIL $R/card.log"; exit 4; }

#!/bin/bash
# Wait until no other user's process holds the U50 (args mention --xclbin or the card BDF) for 2 checks 60 s apart,
# then run the given command. Usage: notes/reloc/card_wait_then.sh <cmd...>
# 2026-11-14: also serialises OUR card runs: a mkdir lock on the shared home (atomic over NFS) held for the whole
# command; a stale lock (owner job no longer running) is broken.
LOCK=/home/$USER/.u50_card_lock
busy() { ssh node08 "ps -eo user,args | grep -E -- '--xclbin|0000:02:00' | grep -v grep | grep -v \"^$USER \"" | grep -q .; }
take_lock() {
  while ! mkdir $LOCK 2>/dev/null; do
    own=$(cat $LOCK/job 2>/dev/null)
    if [ -n "$own" ] && ! squeue -h -j "$own" 2>/dev/null | grep -q .; then echo "breaking stale lock of job $own"; rm -rf $LOCK; continue; fi
    echo "own card run in progress (job $own) $(date +%T)"; sleep 120
  done
  echo "${SLURM_JOB_ID:-$$}" > $LOCK/job
}
take_lock; trap 'rm -rf $LOCK' EXIT
ok=0; while [ $ok -lt 2 ]; do if busy; then ok=0; echo "card busy $(date +%T)"; sleep 120; else ok=$((ok+1)); sleep 60; fi; done
echo "card idle $(date +%T)"; "$@"

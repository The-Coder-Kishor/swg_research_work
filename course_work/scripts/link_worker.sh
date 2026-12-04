#!/bin/bash
# scripts/link_worker.sh (2026-11-30): a Slurm job that keeps its allocation and runs queued link tasks back to back.
# Why: link nodes (node01/02/03/06) are memory-contended; each separate link job has to win a slot again. A worker that
# starts runs every queued task it can (one at a time), so a won slot is reused until the queue is empty.
# Queue: logs/queue/link/pending/<prio>_<name>.task (bash fragment: exports + the command, e.g. `bash scripts/link_xo.sh`).
#   Optional first line `# REQUIRE <path>`: the task is only eligible once <path> exists (e.g. an HLS .xo still building).
# A worker claims a task with an atomic mv into running/, runs it (log logs/queue/link/log/<name>.out), then moves it to
# done/ or failed/ and writes logs/queue/link/events.txt ("END <name> rc=<rc> job=<id> node=<host> <time>").
# Exits after IDLE_MIN minutes (default 20) with an EMPTY queue; while tasks are pending but not yet eligible (REQUIRE file
# not built yet) it keeps the allocation for up to WAIT_MAX_MIN minutes (default 180). Several workers may run at once.
# Usage: sbatch -x node04,node05,node07,node08 -c 4 --mem=72G -J lworker scripts/submit.sh bash scripts/link_worker.sh
REPO=/home/aditya.shankar/genomic_ternary_packing_idea; Q=$REPO/logs/queue/link
mkdir -p $Q/pending $Q/running $Q/done $Q/failed $Q/log
IDLE_MIN=${IDLE_MIN:-20}; WAIT_MAX_MIN=${WAIT_MAX_MIN:-180}; idle=0; waited=0; me="${SLURM_JOB_ID:-$$}@$(hostname -s)"
echo "WORKER_START $me $(date +%FT%T)" >> $Q/events.txt
while :; do
  task=""
  for t in $(ls $Q/pending/*.task 2>/dev/null | sort); do
    req=$(head -1 "$t" | sed -n 's/^# REQUIRE //p')
    [ -n "$req" ] && [ ! -e "$req" ] && continue
    n=$(basename "$t" .task)
    if mv "$t" "$Q/running/$n.task" 2>/dev/null; then task=$n; break; fi
  done
  if [ -z "$task" ]; then
    if ls $Q/pending/*.task >/dev/null 2>&1; then
      waited=$((waited+1)); idle=0; [ $waited -ge $WAIT_MAX_MIN ] && break   # tasks pending on a REQUIRE: hold the slot
    else
      idle=$((idle+1)); [ $idle -ge $IDLE_MIN ] && break
    fi
    sleep 60; continue
  fi
  idle=0; waited=0
  echo "BEGIN $task job=$me $(date +%FT%T)" >> $Q/events.txt
  ( cd $REPO && bash "$Q/running/$task.task" ) > "$Q/log/$task.out" 2>&1; rc=$?
  if [ $rc -eq 0 ]; then mv "$Q/running/$task.task" $Q/done/; else mv "$Q/running/$task.task" $Q/failed/; fi
  echo "END $task rc=$rc job=$me $(date +%FT%T)" >> $Q/events.txt
done
echo "WORKER_EXIT $me idle ${IDLE_MIN} min $(date +%FT%T)" >> $Q/events.txt

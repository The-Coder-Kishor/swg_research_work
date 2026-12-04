#!/bin/bash
# short150 csim list runner: each line = "<subdir> <env> <script args>"; SCRIPT = csim_nw.sh | csim_swg.sh; run P in parallel.
R=/home/aditya.shankar/genomic_ternary_packing_idea/notes/short150
SCRIPT=${SCRIPT:-csim_nw.sh}; OUTB=${OUTB:-$R/csim}
run() { sub=$1; shift; envs=$1; shift; mkdir -p $OUTB/$sub; env $(echo $envs | tr , " ") OUTROOT=$OUTB/$sub SHORT_CYCLES=1 SWGS_CYCLES=1 $R/$SCRIPT "$@" > /dev/null 2>&1; }
export -f run; export R SCRIPT OUTB
grep -v '^#' ${LIST:-$R/csim_list_nw.txt} | xargs -P ${P:-8} -L 1 bash -c 'run $0 "$@"'
echo CSIM_ALL_DONE

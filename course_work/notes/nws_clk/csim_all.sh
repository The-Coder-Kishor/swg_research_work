#!/bin/bash
# nws_clk csim list runner (copy of notes/short4/csim_all.sh): each line = "<subdir> <env> | <csim_short.sh args>".
# = notes/short2/csim_all.sh list + mid-pair bubbles (SHORT_BUBBLE) + new mutants (8 no v hold, 12 drop-flag positive
# control, 13 walker alignment ignores the same-cycle move up; 7 redefined: epoch restarts per job) + scorings.
R=/home/aditya.shankar/genomic_ternary_packing_idea/notes/nws_clk
run() { sub=$1; shift; envs=$1; shift; mkdir -p $R/csim/$sub; env $(echo $envs | tr , " ") OUTROOT=$R/csim/$sub SHORT_CYCLES=1 $R/csim_short.sh "$@" > /dev/null 2>&1; }
export -f run; export R
cat ${LIST:-$R/csim_list.txt} | xargs -P ${P:-8} -L 1 bash -c 'run $0 "$@"'
echo CSIM_ALL_DONE

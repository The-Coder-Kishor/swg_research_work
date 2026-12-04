#!/bin/bash
# SWG-short csim gate list (gate 1): each line = "<subdir> <env,env> <SC tag> | csim_swgs.sh args"; P in parallel.
# SC tag: d = 2 -3 -2 -1, e = 2 -3 -2 -2, p = 3 -1 -1 -1, q = 1 -4 -2 -2, u = 1 -1 -1 -1.
R=/home/aditya.shankar/genomic_ternary_packing_idea/notes/swg_short3
run() { sub=$1; envs=$2; sc=$3; shift 3
  case $sc in d) S="2 -3 -2 -1";; e) S="2 -3 -2 -2";; p) S="3 -1 -1 -1";; q) S="1 -4 -2 -2";; u) S="1 -1 -1 -1";; esac
  mkdir -p $R/csimk/$sub; env $(echo $envs | tr , " ") SC="$S" OUTROOT=$R/csimk/$sub SHORT_CYCLES=1 $R/csim_swgs.sh "$@" > $R/csimk/$sub/_out_$(echo "$sc $*" | tr -c 'A-Za-z0-9' '_').txt 2>&1; }
export -f run; export R
grep -v '^#' ${LIST:-$R/csim_list.txt} | grep . | xargs -P ${P:-4} -L 1 bash -c 'run $0 "$@"'

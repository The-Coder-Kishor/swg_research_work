#!/bin/bash
# Round-2 csim list (gate 2 of notes/short2): each line = "<subdir> <env> | <csim_short.sh args>"; run 8 in parallel.
R=/home/aditya.shankar/genomic_ternary_packing_idea/notes/short2
run() { sub=$1; shift; envs=$1; shift; mkdir -p $R/csim/$sub; env $(echo $envs | tr , " ") OUTROOT=$R/csim/$sub SHORT_CYCLES=1 $R/csim_short.sh "$@" > $R/csim/$sub/_out.txt 2>&1; }
export -f run; export R
cat <<'L' | xargs -P ${P:-8} -L 1 bash -c 'run $0 "$@"'
base X=1 256 8 256 2000 5 mix 64
base X=1 256 8 256 15 1 edge 3
jit SHORT_JITTER=1 256 8 256 1000 7 mix 16
jit SHORT_JITTER=1 256 4 256 500 9 mix 5
base X=1 128 8 128 1000 11 mix 64
jit SHORT_JITTER=1 128 2 128 300 13 mix 7
slow SHORT_JITTER=1,SHORT_SLOWWALK=1 256 8 256 1000 7 mix 16
slow SHORT_JITTER=1,SHORT_SLOWWALK=1 256 8 256 15 1 edge 3
slow SHORT_SLOWWALK=1 256 8 256 512 4 full 64
base X=1 256 8 256 4000 2 mix 64
base X=1 256 8 256 4000 3 full 64
base X=1 256 2 256 400 21 mix 2
base X=1 256 8 256 1024 1 longnb8 64
base X=1 256 2 256 1024 1 longnb2 4
base X=1 256 8 256 2048 3 full 256
base X=1 256 8 256 1000 3 full 13
mut SHORT_JITTER=1 256 8 256 1000 7 mix 16 -DMUT=1
mut SHORT_JITTER=1 256 8 256 1000 7 mix 16 -DMUT=2
mut SHORT_JITTER=1 256 8 256 1000 7 mix 16 -DMUT=3
mut4 SHORT_JITTER=1,SHORT_SLOWWALK=1 256 8 256 1000 7 mix 16 -DMUT=4
mut SHORT_JITTER=1 256 8 256 1000 7 mix 16 -DMUT=5
mut SHORT_JITTER=1 256 8 256 1000 7 mix 16 -DMUT=6
mut X=1 256 8 256 4000 2 mix 64 -DMUT=7
L

#!/usr/bin/env bash
# Regenerates the SW test vector sets into this folder (deterministic: the same command always writes the same file).
# usage: ./make_vectors.sh            all sets
#        ./make_vectors.sh edge       one set: small | mix | 200 | edge
# Generator arguments: gen_sw_vec <file> <pairs> <m low> <m high> <mode> <n max> <fixed n>
#   mode 0 mixed kinds, 1 mutated copies, 3 unrelated, 4 mutated core inside random flanks, 5 edge grid (size grid 1..200 x 1..256, all arguments ignored)
set -e
cd "$(dirname "$0")"
G=$(mktemp)
gcc -O2 -o "$G" gen_sw_vec.c
want="${1:-all}"
run() { [ "$want" = all ] || [ "$want" = "$1" ] && { shift; "$G" "$@"; echo "wrote $1"; }; return 0; }
run small v_small.txt 60 1 200 0 256 0      # 60 pairs, sizes 1..200
run mix   v_mix.txt   400 1 200 0 256 0     # 400 pairs, sizes 1..200
run 200   v_200.txt   120 200 200 4 256 0   # 120 pairs, m = 200
run edge  v_edge.txt  0 0 0 5               # 38,672 pairs, 15 MB: every size 1,2,3,24,25,26,49,50,51,100,150,199,200 x 1..256 against 7 x 7 sequence kinds
rm -f "$G"

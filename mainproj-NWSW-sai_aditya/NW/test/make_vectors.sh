#!/usr/bin/env bash
# Regenerates the NW test vector sets into this folder (deterministic: the same command always writes the same file).
# usage: ./make_vectors.sh            all sets
#        ./make_vectors.sh edge       one set: small | mix | 200 | edge
# Generator arguments: gen_nw_vec <file> <pairs> <m low> <m high> <mode> <n max> <fixed n>   (modes as in ../../SW/test/make_vectors.sh)
set -e
cd "$(dirname "$0")"
G=$(mktemp)
gcc -O2 -o "$G" gen_nw_vec.c
want="${1:-all}"
run() { [ "$want" = all ] || [ "$want" = "$1" ] && { shift; "$G" "$@"; echo "wrote $1"; }; return 0; }
run small v_small.txt 60 1 80 0 60 0        # 60 pairs, sizes 1..80
run mix   v_mix.txt   400 1 200 0 256 0     # 400 pairs, sizes 1..200
run 200   v_200.txt   120 200 200 1 256 0   # 120 pairs, m = 200, n about 195
run edge  v_edge.txt  0 0 0 5               # edge grid as for SW (24 MB)
rm -f "$G"

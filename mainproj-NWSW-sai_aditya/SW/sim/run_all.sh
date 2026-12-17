#!/usr/bin/env bash
# usage: ./run_all.sh <NA>   runs the full vector set (plain and with output stalls) for one array count
set +u
cd "$(dirname "$0")"
NA="${1:-4}"
[ -f ../test/v_edge.txt ] || ../test/make_vectors.sh   # the test sets are generated, not stored
for v in v_small.txt v_edge.txt v_mix.txt v_200.txt; do
  NA=$NA ./run_sim.sh uram $v
done
for v in v_small.txt v_mix.txt; do
  NA=$NA ./run_sim.sh uram $v stall
done
echo ALL_DONE_NA$NA

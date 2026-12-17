#!/usr/bin/env bash
# usage: ./run_hstall.sh <NA>   heavy output backpressure on the vectors that return the most results
set +u
cd "$(dirname "$0")"
NA="${1:-20}"
[ -f ../test/v_mix.txt ] || ../test/make_vectors.sh
for v in v_small.txt v_mix.txt v_200.txt; do
  NA=$NA ./run_sim.sh uram $v hstall
done
echo ALL_DONE_HSTALL_NA$NA

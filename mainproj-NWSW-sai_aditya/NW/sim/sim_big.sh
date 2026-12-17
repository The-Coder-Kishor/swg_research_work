# run on the cluster from a copy of NW/sim next to NW/rtl and NW/test; sets come from ../test/make_vectors.sh
cd "$(dirname "$0")"
for c in "20 8 v_small.txt" "20 8 v_edge.txt" "20 8 v_mix.txt" "20 8 v_200.txt" "20 8 v_mix.txt hstall" "136 8 v_200.txt" "136 8 v_mix.txt hstall" "140 8 v_200.txt"; do
  set -- $c
  NA=$1 NBRAM=$2 ./run_sim.sh uram $3 $4 2>&1 | grep -E "^==|SW RTL|throughput|PASS|FAIL|want"
done
echo SIMBIG_DONE

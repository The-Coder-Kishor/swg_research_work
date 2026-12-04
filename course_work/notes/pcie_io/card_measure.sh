#!/bin/bash
# notes/pcie_io: e2e measurement rows (run inside notes/reloc/card_wait_then.sh).
# Usage: card_measure.sh <build> <host_bin> <tagsfx> [kb list] [extra host args]
R=/home/aditya.shankar/genomic_ternary_packing_idea; B=$1; HB=$2; SFX=$3; KBS=${4:-5000 1250}; shift 4 || shift $#; X="$*"
LOG=$R/logs/pcie_io/card_${B}_${SFX}.log
for K in $KBS; do
  echo "== [$(date +%T)] full 200000 3 kb${K}bal $HB $X" >> $LOG
  env HOST_BIN=$HB POWER=0 bash $R/scripts/run_hw_gl_ev_short.sh $B full 200000 3 io_${SFX}_kb${K}bal --reps 11 --kb $K --kb-balance \
    --inflight 8 --mode evloop --pin 2 --bw-probe --io-threads 2 --conv-threads 1,2,4,8 $X 2>&1 | tail -2 | cut -c1-600 >> $LOG
done
echo CARD_DONE >> $LOG

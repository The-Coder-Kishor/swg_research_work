#!/bin/bash
# Submit the pipeline for one preset with dependencies. Run from the repo root on the build server's login node.
#   bash slurm/submit.sh <preset> [all|csim|cosim|csynth|ooc|build|hls]
#   all = csim + csynth + ooc in parallel, then the chip build after csim passes.
set -eo pipefail
cd "$(dirname "$0")/.."; P=${1:-tcups}; WHAT=${2:-all}
PRESET=$P . ./config.sh; mkdir -p logs
SB="sbatch --parsable -p $SLURM_PARTITION --exclude=$SLURM_EXCLUDE --export=ALL,PRESET=$P"
case $WHAT in
  csim)   $SB slurm/csim.sh ;;
  cosim)  $SB slurm/cosim.sh ;;
  csynth) $SB slurm/csynth.sh ;;
  ooc)    $SB slurm/ooc.sh ;;
  hls)    $SB slurm/build.sh hls ;;
  build)  $SB slurm/build.sh hw ;;
  all)
    J1=$($SB slurm/csim.sh); J2=$($SB slurm/csynth.sh); J3=$($SB slurm/ooc.sh)
    J4=$($SB --dependency=afterok:$J1 slurm/build.sh hw)
    echo "csim=$J1 csynth=$J2 ooc=$J3 build=$J4 (build waits for csim)" | tee -a logs/jobs_$P.txt ;;
  *) echo "unknown stage $WHAT"; exit 2 ;;
esac
echo "[$P] $BUILD_NAME  logs in logs/  ->  bundle dist/$BUILD_NAME.tar.gz when the build finishes"

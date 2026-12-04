#!/bin/bash
# Board check kernel: v++ compile + link of vadd for the U50 (same toolchain / platform as slurm/build.sh).
#SBATCH -J vadd_build
#SBATCH --cpus-per-task=8
#SBATCH --mem=32G
#SBATCH --time=04:00:00
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/../..}"; . ./config.sh; toolchain
: "${U50_PLATFORM_REPO:=$REPO/platforms}"
unset XILINX_XRT
PLAT=$U50_PLATFORM_REPO/$U50_PLATFORM/$U50_PLATFORM.xpfm
OUT=$REPO/builds/vadd; mkdir -p $OUT
W=$SCRATCH/build_vadd_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W; cd $W
printf '[connectivity]\nsp=vadd_1.a:HBM[0]\nsp=vadd_1.b:HBM[1]\nsp=vadd_1.c:HBM[2]\n' > link.cfg
v++ -c -t hw --platform $PLAT -k vadd -o vadd.xo $REPO/tools/vadd/vadd.cpp 2>&1 | tail -5
v++ -l -t hw --platform $PLAT --config link.cfg -j 8 -o vadd.xclbin vadd.xo 2>&1 | tail -8
cp vadd.xclbin $OUT/; cp *.xclbin.info $OUT/ 2>/dev/null || true
echo "VADD_BUILD_DONE $OUT/vadd.xclbin"

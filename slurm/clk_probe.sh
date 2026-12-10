#!/bin/bash
# Probe which v++ -l clock option changes the implementation kernel clock (not just the CU FREQ_HZ attribute).
# Runs the wk link only up to vpl project creation for each variant and greps kernel_clock_freqs in the generated
# vpl scripts. Usage: sbatch slurm/clk_probe.sh  (PROBE_SET=id1: CU on clock id 1)   (C1-C5 showed --clock.defaultFreqHz leaves aclk_kernel_00 at 300)
#SBATCH -J swg_clkprobe
#SBATCH --cpus-per-task=4
#SBATCH --mem=48G
#SBATCH --time=4:00:00
#SBATCH --output=logs/%x-%j.out
set -o pipefail
cd "${SLURM_SUBMIT_DIR:-$(dirname "$0")/..}"; . ./config.sh; toolchain
: "${U50_PLATFORM_REPO:=$REPO/platforms}"; unset XILINX_XRT
PLAT=$U50_PLATFORM_REPO/$U50_PLATFORM/$U50_PLATFORM.xpfm; K=$KERNEL_NAME
XO=${XO:-$REPO/builds/swg_v4_wk_pe256_nb4_nk4_L256/$K.xo}
CUS=$(for k in 1 2 3 4; do printf "%s_%d," $K $k; done); CUS=${CUS%,}
W=$SCRATCH/clkprobe_${SLURM_JOB_ID:-local}; rm -rf $W; mkdir -p $W
v++ -l --list_steps -t hw --platform $PLAT 2>&1 | tail -40
run() { local n=$1; shift; local d=$W/$n; mkdir -p $d; cd $d; cp $XO $K.xo
  printf "[connectivity]\nnk=$K:4\n" > link.cfg
  timeout 3h v++ -l -t hw --save-temps --platform $PLAT --config link.cfg "$@" --to_step ${TO_STEP:-vpl.create_project} \
    --temp_dir _x --log_dir _x/logs -o p.xclbin $K.xo > link.log 2>&1; echo "[$n] rc=$? args: $*"
  grep -rhoE "kernel_clock_freqs \{.{0,240}" _x/link 2>/dev/null | head -1 | sed "s/^/[$n] /"
  grep -rhoE "ap_clk.FREQ_HZ \{[0-9]+\}" _x/link/vivado/vpl/.local 2>/dev/null | sort -u | sed "s/^/[$n] /"
  grep -rhoE "(aclk_kernel_0[01]|clk_kernel_0[01])[A-Za-z_]*[^ ]{0,40}ap_clk|ap_clk[^ ]{0,40}(aclk_kernel_0[01]|clk_kernel_0[01])" _x/link 2>/dev/null | sort | uniq -c | head -4 | sed "s/^/[$n] conn: /"
  grep -rlE "clk_wiz|clock_gen|clkwiz_kernel|ulp_clk" _x/link/sys_link 2>/dev/null | head -3 | sed "s/^/[$n] genfile: /"
  grep -hE "clock|Clock|freq" link.log | grep -vE "60-1306|^INFO: \[v\+\+ 60-1548\]" | head -12 | sed "s/^/[$n] clk: /"
  grep -hiE "error|clock" link.log | grep -v "^INFO: \[v++ 60-1306\]" | head -6 | sed "s/^/[$n] log: /"; }
if [ "${PROBE_SET:-}" = gen ]; then   # P5: CU clock generated from fixed clock 2 (cfgen 83-2244: only fixed clocks {2} can be references)
  run G --clock.freqHz 330000000:$CUS &
  run H --clock.id 2:$CUS --clock.freqHz 330000000:$CUS &
  run I --clock.default_clock_id 2 --clock.default_freqhz 330000000 &
elif [ "${PROBE_SET:-}" = id1 ]; then   # P4: CU on platform clock 1 (aclk_kernel_01, KERNEL 500) instead of 0 (DATA, max 300 on card)
  run E --clock.defaultId 1 --kernel_frequency "0:300|1:330" &
  run F --clock.id 1:$CUS --kernel_frequency "0:300|1:330" &
else
  run A --clock.freqHz 330000000:$CUS &
  run B --kernel_frequency 330 &
  run C --clock.default_freqhz 330000000 &
  run D --kernel_frequency 0:330 &
fi
wait; echo PROBE_DONE

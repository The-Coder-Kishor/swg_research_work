#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
NA="${1:-4}"
mkdir -p logs
N="nwemu_a${NA}"
XO="../rtl/pack_p25_a${NA}_n256_s8/nw_kernel.xo"
XM="../mover/build/mm2s/nw_mm2s.xo"
XS="../mover/build/s2mm/nw_s2mm.xo"
CMD="source ../mover/env.sh >/dev/null; set -e; for i in $(seq -s ' ' 90); do [ -f $XO ] && [ -f $XM ] && [ -f $XS ] && break; sleep 20; done; test -f $XO; test -f $XM; test -f $XS; gcc -O2 -o nw_host_tool ../host/nw_host_tool.c; gcc -O2 -o genvec ../rtl/gen_vectors2.c; ./genvec vectors_emu.txt 8 20 150 1 200; ./nw_host_tool genbin 25 256 8 512 vectors_emu.txt in.bin; make hw_emu NA=$NA; make nw_xrt_host; cd build/hw_emu_a$NA; emconfigutil --platform \$PLATFORM; export EMCONFIG_PATH=\$PWD; export XCL_EMULATION_MODE=hw_emu; timeout 3000 ../../nw_xrt_host nw.xclbin ../../in.bin out.bin 3; ../../nw_host_tool checkbin 25 256 8 512 ../../vectors_emu.txt out.bin"

sbatch --job-name="$N" --partition=debug --nodes=1 --ntasks=1 \
       --cpus-per-task=8 --mem=32G --time=02:00:00 --exclude=node05 \
       --output="logs/$N-%j.log" --wrap="$CMD"
echo "log: logs/$N-<jobid>.log"

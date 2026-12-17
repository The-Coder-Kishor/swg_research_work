SHELL := /bin/bash
ENV   := source $(CURDIR)/env.sh >/dev/null;

local:
	mkdir -p build
	g++ -std=c++17 -O2 -Wno-unknown-pragmas -Ishim -o build/movers_local movers.cpp movers_tb.cpp
	build/movers_local full
	build/movers_local

csim_mm2s:
	$(ENV) vitis-run --mode hls --csim --config hls_mm2s.cfg --work_dir build/mm2s

csim_s2mm:
	$(ENV) vitis-run --mode hls --csim --config hls_s2mm.cfg --work_dir build/s2mm

csynth_mm2s:
	$(ENV) v++ -c --mode hls --config hls_mm2s.cfg --work_dir build/mm2s

csynth_s2mm:
	$(ENV) v++ -c --mode hls --config hls_s2mm.cfg --work_dir build/s2mm

cosim_mm2s:
	$(ENV) vitis-run --mode hls --cosim --config hls_mm2s.cfg --work_dir build/mm2s

cosim_s2mm:
	$(ENV) vitis-run --mode hls --cosim --config hls_s2mm.cfg --work_dir build/s2mm

csim_mm2s_lean:
	$(ENV) vitis-run --mode hls --csim --config hls_mm2s_lean.cfg --work_dir build/mm2s_lean

csim_s2mm_lean:
	$(ENV) vitis-run --mode hls --csim --config hls_s2mm_lean.cfg --work_dir build/s2mm_lean

csynth_mm2s_lean:
	$(ENV) v++ -c --mode hls --config hls_mm2s_lean.cfg --work_dir build/mm2s_lean

csynth_s2mm_lean:
	$(ENV) v++ -c --mode hls --config hls_s2mm_lean.cfg --work_dir build/s2mm_lean

cosim_mm2s_lean:
	$(ENV) vitis-run --mode hls --cosim --config hls_mm2s_lean.cfg --work_dir build/mm2s_lean

cosim_s2mm_lean:
	$(ENV) vitis-run --mode hls --cosim --config hls_s2mm_lean.cfg --work_dir build/s2mm_lean

clean:
	rm -rf build

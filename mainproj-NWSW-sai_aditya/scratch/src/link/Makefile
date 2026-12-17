SHELL := /bin/bash
ENV   := source $(CURDIR)/../mover/env.sh >/dev/null;
NA    ?= 4
FREQ  ?= 300
SFX   ?=
XO_MM2S := $(CURDIR)/../mover/build/mm2s$(SFX)/nw_mm2s.xo
XO_S2MM := $(CURDIR)/../mover/build/s2mm$(SFX)/nw_s2mm.xo
XO_CORE := $(CURDIR)/../rtl/pack_p25_a$(NA)_n256_s8/nw_kernel.xo

hw_emu:
	mkdir -p build/hw_emu_a$(NA)
	$(ENV) cd build/hw_emu_a$(NA) && v++ -l -t hw_emu --platform $$PLATFORM --config $(CURDIR)/link.cfg --kernel_frequency $(FREQ) -o nw.xclbin $(XO_MM2S) $(XO_S2MM) $(XO_CORE)

hw:
	mkdir -p build/hw_a$(NA)_f$(FREQ)$(SFX)
	$(ENV) cd build/hw_a$(NA)_f$(FREQ)$(SFX) && v++ -l -t hw --platform $$PLATFORM --config $(CURDIR)/link.cfg --kernel_frequency $(FREQ) -o nw.xclbin $(XO_MM2S) $(XO_S2MM) $(XO_CORE)

nw_xrt_host: ../host/nw_xrt_host.cpp
	$(ENV) g++ -std=c++17 -O2 -I$$XILINX_XRT/include -o $@ $< -L$$XILINX_XRT/lib -lxrt_coreutil -pthread

clean:
	rm -rf build nw_xrt_host

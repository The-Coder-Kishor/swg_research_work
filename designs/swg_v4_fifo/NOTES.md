# swg_v4_fifo: swg_v4_nh + words FIFOs bound to SRL (one change)
v4_nh OOC NB4 util_hier: each fill -> walker `words` FIFO (spkt_t = 256 b window + 3 b epoch, depth 8; 2 per engine)
is 786-816 LUT (152 LUTRAM + ~640 logic: the LUTRAM FIFO's output/bypass path), i.e. ~1.6k LUT per engine (~5 %),
and the NB4 worst path (-0.19 ns) ends in it. Change: `bind_storage variable = words type = fifo impl = srl`
(same depth, same behaviour; only the FIFO implementation changes). Expect ~270-300 LUT per FIFO.
## Log
- csim 143864, cosim 143865, OOC NB1 143863 (compare CU to probe base 39.1k).
- csim 143864: CSIM_PASS (46; abort = MUT1 SWG_RANGE run). cosim 143865: COSIM_PASS (50/50).
- OOC NB1 143863: CU 39.4k (base 39.1k), 352 MHz (base 391). words FIFO as SRL: 860 LUT each (722 logic + 139 SRL) vs LUTRAM 819-844: no saving, and the FIFO's addr_reg fan-out became the worst path (-0.24 ns). NOT KEPT. The ~650 logic LUT per FIFO is the 259-b read mux / output stage, independent of the storage type; only a narrower words packet would cut it.

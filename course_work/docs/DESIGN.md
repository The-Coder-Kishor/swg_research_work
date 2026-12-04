# DESIGN — packed traceback storage in DP-HLS Kernel #1

All three designs come from one source tree (`dphls/`, forked from DP-HLS e9af2a4). The only code that
differs between them is `dphls/include/tb_mem.h` plus the `#if TB_SCHEME` branch in `Align::ArrangeTBP`
(`dphls/src/align.cpp`). `PE_func` (`GlobalLinear::PE::Compute`), scoring, the wavefront loop, the
traceback FSM (`Traceback::TracebackFixedSize` / `NextAddressFixedSize`) and the host interface are
identical. A design is chosen with `-DTB_SCHEME=0|1|2` and, optionally, its memory primitive with
`-DTB_IMPL=0 (tool default)|1 BRAM|2 URAM|3 LUTRAM`.

## Where the traceback memory sits in DP-HLS

`Align::Rectangular::AlignStatic` owns `tbp_matrix`. Query rows are processed in chunks of `PE_NUM`.
In each chunk, wavefront `i` (II=1 loop `Iterating_Wavefronts`) makes every PE produce one 2-bit pointer,
which is written at *physical column* `p_col = chunk*(MAXR+PE-1) + i`. The address is the same for
all PEs, and every address is written exactly once per alignment.
`TBMEM_SIZE = (MAXQ/PE) * (MAXR+PE-1)` words.

Traceback is sequential. It runs one cell per cycle at II=1 and reads `(pe, col)`. Up and left
moves go to `col-1` and diagonal to `col-2`; a chunk crossing goes from `pe=0` to `pe=PE-1` and
subtracts the chunk width.

## Schemes

| scheme | storage | word | banks | write per wavefront |
|---|---|---|---|---|
| 0 `perpe` (DP-HLS default) | `tbp_t m[PE][TBMEM_SIZE]`, cyclic partition dim 1 | 2 b | PE | PE predicated 2-bit writes, one per bank |
| 1 `bin` (binary-merged) | `ap_uint<2PE> m[TBMEM_SIZE]` | 2·PE b | 1 | one word write; PE p at bits [2p+1:2p] |
| 2 `r3` (radix-3-merged) | `ap_uint<8⌈PE/5⌉> m[TBMEM_SIZE]` | 8·⌈PE/5⌉ b | 1 | one word write; group g = PEs 5g..5g+4 → byte g |

Merged words are written without a write mask. Predicated-off PEs store don't-care cells, which is safe
because each address is written once and traceback never reads cells outside the alignment.
(`perpe` keeps DP-HLS's per-PE predicate.)

### Radix-3 encoder (scheme 2, design A "byte groups")
`digit = tbp - 1` (TB_LEFT=1→0, TB_DIAG=2→1, TB_UP=3→2), so `byte = d0 + 3d1 + 9d2 + 27d3 + 81d4` ≤ 242.
Each term `d·3^k` is a constant select (`d==1 ? 3^k : d==2 ? 2·3^k : 0`), and an adder tree sums them.
The first version used `*3^k`, and HLS mapped those multiplies to DSPs (18–31 per block). Explicit
shift-adds still got re-canonicalised into a `mac_muladd` DSP. The select form keeps them in fabric.
When PE is not a multiple of 5, the last group is padded with zero digits (PE=64: 13 bytes = 104 b; HLS
trims the constant-zero top bits to 103 b).

### Radix-3 decoder
Traceback reads the whole word at `col`, selects byte `pe/5`, and takes digit `pe%5` from a
256×10-bit table (five 2-bit digits per byte). It returns `digit+1` as `tbp_t`. `pe/5` and `pe%5`
come from 256-entry constant tables. All three tables are **fully partitioned** so they become
combinational LUT logic. As a plain ROM, the 1-cycle read latency landed on the traceback
address recurrence (pointer → next address) and HLS achieved only **II=2**. Partitioned, it is II=1, the
same as `bin`/`perpe`. So no extra traceback cycles per step.

### Timing variants of the decoder (opt-in flags; all bit-exact in csim at PE 7/36/45/64)
- `TB_R3_DECODE_ALL=1` (decode-first, r3 only; `tb_mem.h`). The word is decoded for every PE position in parallel:
  digit p is a fixed function of byte p/5. The runtime `pe` then drives a plain PE:1 select of 2-bit values, the
  same select `bin` has. This removes the pe→group/digit tables and the byte mux from the recurrence.
- `TB_SPEC_NEXT=1` (all schemes; `traceback.h`). The left/up/diagonal next addresses (col-1, col-2 or the chunk
  wrap) are computed from registered state in parallel with the read, and the decoded pointer only selects among
  them. This takes the CARRY8 subtractors off the read→address path.
- Measured: specda gives r3_36 220 → 234 MHz and r3_45 217 → 221. Logic levels drop from 11 to 7–8, but the
  traceback path is still critical. spec alone: r3_36 222, bin36 253 → 248, bin45 238 → 232. Neither is enabled
  in the main comparison builds.
- `TB_II=2` (all schemes; `traceback.h` + `align.cpp`, 2026-10-13). `TracebackLoop` is pipelined at II=2 and the
  URAM binding gets `latency = 2`, so the URAM read → decode → next-address recurrence has two cycles. Costs
  ~2.8k cycles per alignment at L2048 (C 52.5k → 55.2k). r3 NB4×NK5 (20 blocks): 95 → 125 MHz, 29.4k → 39.7k
  aln/s; still below r3 16 blocks at II=1 (41.2k). Not enabled in the main builds.

## I/O padding for non-power-of-two N_B (`dphls_pad/`, 2026-10-13)
`N_B_IO` (default `N_BLOCKS`) sets the I/O lane count of every N_B-shaped top-level port; only `N_BLOCKS` blocks
are instantiated. With padding, `querys`/`references` are `ap_uint<8·N_B_IO>[L]` rows (byte j = lane j, the same
memory layout as `char_t[L][N_B_IO]`). Per-lane `char_t[L][8]` does not work: HLS removes the unused pad loads,
the row becomes 5 bytes again, and widening fails. Pad lanes of `tb_streams`/`tb_is`/`tb_js` are written as 0.
Host: `host/host_pad.cpp` (NB pairs per launch, NBIO for sizes and strides), run via `scripts/run_hw_pad.sh` /
`scripts/campaign_pad.sh`. **The stock `run_hw.sh` picks the unpadded host and mismatches on pad builds.**

## SW and affine hardware hosts (2026-10-13)
`host/host_kern.cpp` (from `host_gl.cpp`): local linear by default; `-DKERN_AFFINE` uses the 5-penalty struct
(open, extend, mismatch, match, linear_gap) and reports the buffer-full flag. Built by
`scripts/build_host_kern.sh <sl|ga> NB L`, run by `scripts/run_hw_kern.sh` with `tools/sw_ref.py` /
`tools/affine_ref.py` as oracles. Details: notes/hw_followups/SW_AFFINE.md.

## Write-path variants
- **E6 shared port** (`TB_PORT_BITS=72`). The TB memory is a single 72-bit-wide, single-port array, with
  `array_partition off` so HLS cannot add banks. A wavefront word is written as ⌈W/72⌉ consecutive sub-words, so
  the wavefront II equals that count. bin: 72/90/128 b → II 1/2/2 at PE36/45/64. r3: 64/72/104 b → II 1/1/2.
  Traceback reads the one sub-word holding the needed byte or bit pair (`ReadSub`).
- **E7 traceback to HBM** (`dphls/src/align_tbhbm.cpp`, kernel `seq_align_tbhbm`). Each block streams its packed
  wavefront words through an `hls::stream` to a Writer that packs them into 512-bit beats on its own m_axi port.
  - bin: 128-b words fill fixed slots.
  - r3: 104-b words straddle beats, so the Writer uses a 1024-bit accumulator with a variable shift and a tail
    flush.
  - The host decodes and traces back (`host/tbhbm_decode.h`). TB ports are assigned to HBM[16 + i mod TBCH].
  - There is no on-chip traceback, so E7 measures the write path only.

## Primitive outcome (post-route, Vivado AUTO; see REPORT.md §2)
- perpe banks always become LUTRAM, about 1 LUT per 64 b plus overhead; payload fill is ~98 %.
- Merged words up to 72 b take 1 URAM. Wider words take 2 URAM, or RAMB36 tiles in 512×72 where Vivado prefers
  them: r3's 96–104 b, bin's 90 b and 256 b.

## Status of choices still open
- Which memory primitive. HLS reports URAM for both merged schemes, but post-route Vivado AUTO moves r3's
  96–104-b words (PE60/64/65) and bin's 90-b and 256-b words (PE45/128) to RAMB36 (see Primitive outcome above).
  Forcing one primitive per pair (`TB_IMPL=1|2`) would give like-for-like area. Not built: area does not limit
  N_B at L=256.
- N_PE not a multiple of 5: the padded-group approach (PE=64) is built; PE ∈ {60, 65} requires L to be a
  multiple of PE (DP-HLS static_assert), so E3 uses L=240/260 for those points.

# How SWG went from 523 to 944.6 GCUPS on the U50: every improvement explained

This report explains each step that took Smith-Waterman-Gotoh (local alignment, affine gaps, full traceback, 256 × 256
reads) on the Alveo U50 from the earlier **523 GCUPS** chip to the measured **944.6 GCUPS** (v4_qr, 2026-12-01). For
each step it covers:
- what the technique is (difference PE, C-slow and so on);
- why it helps on an FPGA;
- what changed in the code;
- what it measured.

Numbers come from `designs/README_PROGRESS.md`, the per-design `NOTES.md` files and
[U50_v4_qr_2026-12-01.md](U50_v4_qr_2026-12-01.md).

---

## Part 1: Background you need first

### 1.1 The algorithm
For a query `q` (rows i) and a reference `r` (columns j), SWG fills three score matrices. With `o` = gap open and
`e` = gap extend (both negative), and `s(i,j)` = match or mismatch score:

```
I(i,j) = max( H(i,j-1) + o + e ,  I(i,j-1) + e )        gap in the query   (horizontal move)
D(i,j) = max( H(i-1,j) + o + e ,  D(i-1,j) + e )        gap in the reference (vertical move)
H(i,j) = max( 0 , H(i-1,j-1) + s(i,j) , I(i,j) , D(i,j) )
```

- The `0` makes it **local**: an alignment may start anywhere.
- The answer is the cell with the highest H, plus the **traceback**: the path of moves (match, insertion, deletion)
  from that cell back to where the score fell to 0.
- To trace back, the hardware stores a small **pointer** for every cell. Here the pointer is 4 bits: 2 bits for which
  of the three choices won, 1 bit for "I was extended, not opened", and 1 bit for "D was extended".

**CUPS** (cell updates per second) counts filled cells. One 256 × 256 pair is 65,536 cells, so
`GCUPS = alignments/s × 65,536 / 10⁹`. All numbers in this report include the traceback, not just the scores.

### 1.2 The hardware structure (unchanged across all versions)

```
 host ──PCIe──► HBM ──► CU (compute unit) ×4 ─┬─ engine ×4 ─┬─ fill: 256 PEs (systolic array)
                                              │             ├─ pointer store (BRAM, 2 sets)
                                              │             └─ 2 walkers (traceback)
                                              └─ loaders, Gather, AxiW (shared I/O)
```

- **PE (processing element):** the hardware that computes one cell per clock. An engine has **256 PEs in a column**.
  PE i holds query base i permanently ("query resident"). Reference bases enter at the top, one per cycle, and move
  down one PE per cycle. Each cycle, every PE computes the cell (its row, the column passing through it), so 256 cells
  of an anti-diagonal are filled per cycle. This is a **systolic array**: each PE talks only to its neighbour above
  (for D and H) and to its own state from the previous column (for I and H).
- **Engine:** 256 PEs + a pointer store + 2 traceback walkers. One engine finishes about one 256 × 256 pair every
  ~260 cycles.
- **CU (compute unit):** one HLS kernel instance holding NB engines plus the shared input/output logic. v4_qr has
  NB = 4 engines per CU and NK = 4 CUs, so **16 engines**.
- **Pointer store and double buffering:** the fill writes each cell's 4-bit pointer into BRAM. The store has
  **2 sets** (pair streams) × 4 slots. While walker A traces pair k back through one slot, the fill is already
  writing pair k+1 into another. The fill never waits for traceback, and traceback never waits for the fill.
- **Free-running tasks (`hls::task`):** fill and walkers are endless processes connected by FIFOs. They are not
  started and stopped per kernel call, so there is no pipeline fill/drain per call and no global stall-enable net
  (a huge-fanout signal that used to cap the clock).
- **Batching (KB):** each kernel call carries thousands of pairs (3,125 per engine in the headline run). Call
  overhead is paid once per batch. The host keeps 8 calls in flight per CU, so a new batch is ready when one ends.
  This is why measured efficiency is **97.2 %** of the theoretical cells per cycle.

### 1.3 The only equation that matters
```
GCUPS = engines × 256 PEs × clock × efficiency
      = 16      × 256      × 237.3 MHz × 0.972 = 944.6
```
Efficiency is already ~97 %, so there are only two knobs:
1. **More engines**: each engine must use fewer LUTs (U50: ~440k LUT usable by kernels after the shell).
2. **Higher clock**: shorten the longest wire or logic path.

Every improvement below turns one of these knobs. The projection used before each build was
`engines = 440k / LUT per engine` and `chip clock ≈ 0.65 × one-CU out-of-context (OOC) Fmax`. It predicted 953 and
the chip measured 944.6 (−0.9 %).

**Starting point:** the proven 523 GCUPS design (`swg_short3cs_a`) used ~60k LUT per engine: 8 engines at 264 MHz.
A linear-gap Needleman-Wunsch engine in the same framework used ~13.5k, which is why NW reached 2 TCUPS. The affine
PE was the problem: about **168 LUT per PE** in v3_cs, against ~30 for NW.

---

## Part 2: The improvements, in order

| step | design | lever | LUT / engine | OOC Fmax | projected GCUPS |
|---|---|---|---|---|---|
| 0 | swg_short3cs_a | earlier design | ~60k | (377) | 523 measured |
| 1 | v2 → v3_flat | cell rebuilt; latency bound | 67.9k → 67.6k | 149 → 129 | 143 → 124 (setbacks) |
| 2 | v3_cell | **difference PE** (ADiffPES) | 53.9k | 305 | 391 |
| 3 | v3_cs | **2-way C-slow** | 51.1k | 356 | 456 |
| 4 | v4_fix | **compile-time scoring** | 44.4k | 372 | 536 |
| 5 | v4_narrow | **narrow fields** (unsigned offsets) | (HLS −3.4 %) | — | — |
| 6 | v4_nh | **H accumulated in the column carry** | 33.1k | 358 | 746 |
| 7 | v4_fo | **registered per-bank store** | 33.1k | 381 | 794 |
| 8 | v4_ec | **relative column carry** | 31.9k | 357 | 744 |
| 9 | v4_dsph | **carry adds in DSP48E2 SIMD lanes** | 26.72k | 363 | 931 |
| 10 | v4_qr | **registered query-staging shift** | 26.53k | 372 | 953 → **944.6 measured** |
| 11 | chip build | m_axi buffers in URAM; patched platform | — | 237.3 MHz chip | **944.6** |

Fill LUT per PE: **168** (v3_cs) → **~98** (v4_nh) → **~72** (v4_dsph). That is the core of the 1.8× speed-up.

### Step 1: Rebuilding the cell, and two setbacks (v2, v3_flat)
**Idea (v2):** drop everything the old engine carried per PE that a smarter structure could do once:
- per-PE best-score trackers and a 256:1 scanner to find the maximum;
- per-PE copies of the scoring constants and the column index.

The maximum is instead found by a **column carry**. A running "best so far in this column" value travels down the
column with the reference base. Each PE compares its own H against it and passes the larger value on, so the bottom
of the array sees the column's best. A small **bottom tracker** keeps the best over all columns. Registers per PE went
from ~267 to ~57 on paper.

**What went wrong:** HLS read each PE's handoff to the PE below as a dependency through memory. It placed PE k's
logic in pipeline stage k, turning one cycle of work into a **257-stage staircase**. Every per-PE input then needed
up to 256 delay registers. The result: 67.9k LUT and 149 MHz.

**v3_flat** added `#pragma HLS latency max = 2` to force the whole array into one stage. That cut flip-flops by 57 %
but showed the real problem: the cell itself was a **22-logic-level chain** (129 MHz). Lesson: the cell's math had to
change, not just its schedule.

### Step 2: Difference PE (v3_cell, "ADiffPES")
**What a difference PE is.** A normal PE stores absolute scores: H, I and D can reach 512+ and need 11–12 bits. But
neighbouring cells differ by only a few points. With match 2 and penalties −1 to −3, `H(i,j) − H(i−1,j)` always
stays within a tiny range (here [−3, 5]). The max() decisions depend only on **which candidate is larger**, and that
can be decided from differences alone. Shifting every candidate by the same amount does not change which one wins.

So the PE stores small **differences** instead of absolute values:

| stored | meaning | bits |
|---|---|---|
| V | H(i, j) − H(i−1, j): vertical difference | 4–5 |
| U | H(i−1, j) − H(i−1, j−1): passed down from above | 4–5 |
| x | I − H_left: how far the gap-in-query score is below H | 3–5 |
| y | D − H_up: same for the gap in the reference | 3–5 |

The three candidates, all relative to the diagonal H(i−1, j−1), become:
```
cI = V_left + x      (insertion candidate)
cD = U_up   + y      (deletion candidate)
s' = match/mismatch score, already clamped (see below)
```
The cell picks the largest (2 parallel adds → 3 compares → one select), then derives the new V, U, x, y by
subtracting. The NW design uses the same idea with **2-bit** differences, which is why its PE is ~30 LUT. Affine needs
more fields, but each is a few bits instead of 11.

**Folding the clamp at 0.** In local alignment, `max(0, …)` needs the absolute H. The PE computes
`s' = max(s, −H(i−1,j−1))` **one column early**, in a separate precompute stage, from the H of the PE above. That takes
the clamp out of the cell's critical loop. Clamping a candidate at −Hd is the same as clamping the result at 0.

**Result:** 10 logic levels instead of 22. 53.9k LUT/engine and **305 MHz** OOC, so ~8 engines and **391 GCUPS**
projected, 2.7× v2.

### Step 3: C-slow (v3_cs)
**What C-slow is.** A PE's new value depends on its own previous value (the left neighbour in the matrix is the same
PE one cycle earlier). That **loop** must finish in one clock period, and adding pipeline registers would break it:
the next column would read a value that is not ready.

C-slowing (Leiserson & Saxe's retiming trick) gets around this. Split the loop into **C = 2 stages** with a register
in the middle, and feed **2 independent pairs**, A and B, interleaved by cycle:

```
cycle:    1        2        3        4
stage 1:  A col j  B col j  A col j+1  B col j+1
stage 2:  –        A col j  B col j    A col j+1
```

Each pair advances one column every 2 cycles, but stage 1 and stage 2 are always busy with one pair or the other.
So each PE still finishes **one cell per cycle**, while the logic between registers is halved and the clock can
almost double.

Costs:
- the state registers are duplicated, one copy per stream;
- the deskew and delay lines double in depth;
- the 2 streams map naturally onto the 2 pointer-store sets and the 2 walkers.

**Here:** stage 1 = candidate adds, compares and select; stage 2 = new V, U, x, y, flags and H. 51.1k LUT
(registers are cheap; LUTs actually fell 5 %). Clock **305 → 356 MHz**. **456 GCUPS** projected.

### Step 4: Compile-time scoring (v4_fix)
**What it is.** With run-time scoring, the four penalties arrive per call and are compared or added inside every PE,
so every comparator has two variable inputs. If the scoring is fixed when the bitstream is built (`-DSWG_FIXED_SC`,
here 2/−3/−2/−1), each penalty is a **constant**. A compare against a constant needs far fewer LUTs than a compare
between two signals; often the whole compare folds into one LUT. Adds of a constant shrink the same way.

**Cost:** one bitstream per scoring scheme. The host forces the compiled scoring, and a deliberate test
(`v4_mutsc`: built for one scoring, checked against another) must fail, which proves the constants are really used.

**Result:** fill −17 % after routing (HLS predicted only −4 %). 44.4k LUT/engine, 372 MHz, **536 GCUPS**.

### Step 5: Narrow fields as unsigned offsets (v4_narrow)
**What it is.** Once scoring is fixed, every field's exact range is known:
- V and U lie in [o+e, max score − (o+e)];
- x and y lie in [o+e, 0].

Storing each value **minus its minimum** makes it non-negative and narrow: x, y 5 → 2 bits; V, U 5 → 4 bits;
candidates and differences 6–7 → 4 bits. The offsets cancel in every compare, because both sides are shifted the
same. csim-only range asserts (`SWG_RANGE`) abort if any value ever leaves its range, so a wrong bound fails loudly.

**Result:** only −3.4 % in HLS by itself. The HLS binding report showed why: the remaining big item was the **11-bit
absolute H** path, about a quarter of the fill's operator LUTs. That led to step 6.

### Step 6: H accumulated in the column carry (v4_nh = narrow + "hacc")
**What it is.** The cell works on differences, but two things still need the absolute H:
- the clamp precompute (−H(i−1, j−1));
- the column-max carry.

Before, every PE kept an 11-bit H register with an 11-bit add, an 11-bit subtract and an 11-bit mux.

Since `H(m, j) = H(m−1, j) + V(m, j)`, absolute H can be **rebuilt as it flows down the column**. The column carry,
which already travels down with the max, also carries a running sum: each PE adds its own small V. The PE no longer
stores H at all. It reads H(i−1, j−1) for the clamp from the carry passing by.

**Result:** fill **25.2k LUT = ~98 LUT/PE** (target met; −43 % vs v3_cs after routing). Engine 33.1k, 358 MHz,
**746 GCUPS**. The ablation probes then broke the fill down: column-carry max 4.6k, s' clamp path 3.9k, pointers
2.7k, core cell ~14k.

### Step 7: Registered per-bank store (v4_fo): a clock fix
**What it is.** The worst timing paths were **fanout**, not logic. One stream-phase register and the pipeline enable
drove the address and enable pins of **all 64 pointer-store BRAMs**, which are spread across the whole 256-PE array.
One signal had to reach 64 far-apart places in one cycle, so routing delay was 88–94 % of the path.

The fix: each bank of 32 PEs registers its own store write (valid, address, word) and writes to its BRAM **one cycle
later**. The BRAM pins are now driven by a register placed next to them. The walker job is issued one column later,
so it never reads a pointer that has not landed (csim checks this with `SWG_STORE_LATE`).

**Result:** same LUTs, **358 → 381 MHz**, **794 GCUPS**. This is the textbook FPGA rule: register signals before a
large fanout.

### Step 8: Relative column carry (v4_ec)
**What it is.** The max carry compared an 11-bit running sum against an 11-bit best, then did an 11-bit 2:1 select,
behind the add.

The carry instead stores the best **relative to the running H**: `e = best − H`. "Is this H a new best?" becomes
"is `e − V` negative?", which is one subtract and its sign bit. It no longer waits for the running-H add, and the
11-bit select becomes an AND with "not taken". The bottom tracker adds H back once per engine, not once per PE.

**Result:** −3.6 % LUT (31.9k), same clock. Small by itself, but it set up step 9: both carry operations now have
the form "x + V".

### Step 9: Carry adds in DSP48E2 SIMD lanes (v4_dsph): the biggest single area cut
**What a DSP48E2 is.** The U50 has **5,952 DSP slices**: hard multiply-add blocks that a LUT design leaves unused. Each
has a 48-bit adder (ALU), which can be split into independent **SIMD lanes** (for example 4 × 12 bit) as long as no
carry crosses between lanes.

**What changed:** per PE, two ~11-bit adds share the operand V:
- the running H: `ha + V`;
- the relative max: `~e + V`.

Two PEs' worth (4 lanes, with zero guard bits between lanes) go into **one 48-bit DSP add**. That is
**128 DSPs per engine** (2,048 total, 34 % of the chip), replacing what was the largest remaining LUT block.

**The trick that kept the clock:** an earlier attempt (v3_dsp) lost 9 % clock because a DSP sat in the middle of a
combinational path. Here the DSP's output **is** the stage register: nothing sits between the add and the
register, so Vivado packs it as the DSP's own P register. The compare that used to follow moves one cycle later,
into the next stage's input.

**Result:** fill **18.6k (−24 %) = ~72 LUT/PE**. Engine **26.72k**, so **~16 engines** fit. 363 MHz, **931 GCUPS**.

**What didn't work:** putting the 4-bit stage-2 subtracts in DSPs too (v4_ds2) made things **+15 % worse**. The
operand muxes around the DSP cost more than tiny 4-bit adds in fabric. DSPs only pay off for ≥ ~8-bit adds on plain
registers.

### Step 10: Registered query-staging shift (v4_qr): the final clock fix
**What it is.** Before each pair, the next query is shifted into the PEs' staging registers (256 × 3 bits per
engine). The shift-enable was computed **combinationally** in the same cycle from several stream-state signals
(`!qfull && more && qleft > 0`), then had to reach all 768 staging flip-flops. Same fanout problem as step 7, plus logic
in front of it.

The fix: decide the shift in the stream's turn and **apply it in its next turn**, so the enable is a plain register
that Vivado can replicate near its loads. The query finishes loading one stream turn (2 cycles) later per pair; the
start token still waits for it, so correctness is unchanged.

**Result:** 26.53k LUT/engine, **372 MHz** OOC, **953 GCUPS projected**. Chosen for the chip.

### Step 11: Getting it onto the chip
Three build problems, none of them in the design:
1. **BRAM overflow in SLR0** (560 needed, 552 sites). The 512-bit AXI read buffers used 16 BRAM per CU. Fix: put
   those buffers in **URAM**, which was unused (`tcl/hls_pre_chip.tcl`). That gives 256 BRAM per CU.
2. **Vivado 2025.1 could not decrypt one platform IP** (a clock-metadata adapter encrypted in 2019). It is just a
   wire, and AMD ships a plain copy in the same archive. `tools/make_u50_platform_2025.sh` swaps it in.
3. **SLR placement:** 2 CUs pinned to each of the U50's two dies (SLR0 / SLR1), so both halves of the FPGA are
   filled evenly.

**Measured:** v++ auto-scaled the clock to **237.3 MHz** (projection 242). 14.41 M alignments/s = **944.6 GCUPS**,
**bit-exact** on all 5 test sets (217,023 pairs, 0 mismatches, 0 dropped jobs), efficiency 97.2 %.

---

## Part 2b: The final architecture (v4_qr) in detail
Source: `designs/swg_v4_qr/src/short_top.cpp` (one file: the kernel top `seq_align_multiple_static`, `ShortCore`,
the loaders, `FillTask`, `WalkTask`, `Gather`, `AxiW`).

### A. Chip level
```
            PCIe Gen3 x16
 host ────────────────────────► HBM2 (32 pseudo-channels)
                                  │ CU k uses HBM[3k] (query+ref), HBM[3k+1] (lengths, penalties), HBM[3k+2] (output)
        ┌─────────── SLR1 ─────────┴──────────┐
        │   CU2 (4 engines)   CU4 (4 engines)  │
        ├─────────── SLR0 ────────────────────┤
        │   CU1 (4 engines)   CU3 (4 engines)  │   + static shell (PCIe DMA, HBM controllers)
        └─────────────────────────────────────┘
 16 engines x 256 PEs = 4,096 PEs, each one cell per cycle at 237.3 MHz
```
| resource (whole chip incl. shell) | used | of U50 | per CU |
|---|---|---|---|
| LUT | 568k | 65 % | ~106k (26.5k per engine) |
| FF | 841k | 48 % | ~156k |
| RAMB36 | 1,205 | **90 %** | 256 (64 per engine: pointer stores) |
| URAM | 76 | 12 % | 18 (AXI read buffers) |
| DSP | 2,052 | 34 % | 512 (128 per engine: column carry) |

Each CU is pinned to one SLR, and both SLRs hold 2 CUs. Inputs and outputs stay on the CU's own 3 HBM channels, so
CUs never compete for memory. Memory traffic is only ~1–2 % of HBM bandwidth.

### B. What the host does (`host/host_la_evloop_short.cpp`)
1. Packs the pairs into HBM buffers: query and reference bases, lengths and penalties. Every call carries KB batches;
   batch `kb` holds one pair per engine, so engine b of a CU aligns pair (kb, b).
2. Event loop: keeps **8 calls in flight per CU** on 4 CUs. When a call ends, the next is already queued, so the
   free-running engines never idle between calls.
3. Reads back, per pair: `tb_i`, `tb_j` (the best cell, i.e. where the alignment ends) and the **path**: 4-bit move
   codes from the end back to the start, 16 per 64-bit word, terminated by code 0. Bit 15 of `tb_i` is the sticky
   **drop flag**: it is set if the hardware ever lost a job. It never has.

### C. Inside one CU: a dataflow of free-running processes
```
 HBM[3k] ──► LoaderQ ── query words (64 bases x 2 b = 128 b) + Lq ──┐
 HBM[3k+1]─► LoaderR ── reference words, lengths, per-call cmd ─────┤
                                                                     ▼  (per engine b = 0..3)
                                   ┌──────────────── FillTask<b> ─────────────────┐
                                   │ 256 PEs + column carry + pointer store (BRAM) │
                                   └───┬──── jobs {i*, j*, slot} ──┬───────────────┘
                                       │  column reads / words     │
                                   WalkTask<b,0>              WalkTask<b,1>      (stream 0 / stream 1)
                                       └──────── paths ───────────┘
                                                   ▼
                              Gather (all 4 engines, per batch) ──► AxiW ──► HBM[3k+2]
```
- **LoaderQ / LoaderR** read 512-bit AXI beats and repack the bases to 2 bits each (A/C/G/T). Each engine gets its
  own FIFOs, split by stream (pair parity). LoaderR also sends each engine one **command per call**: the number of
  pairs. With fixed scoring the scoring values are ignored.
- **FillTask** (one per engine) is an `hls::task`: powered on once, then one iteration per clock forever. No per-call
  start or stop.
- **WalkTask** (two per engine, one per stream) is also free-running. Each serves traceback jobs as they arrive.
- **Gather** collects the paths of all engines for a batch and formats fixed-size 512-bit output beats. **AxiW** is the
  only writer to the output HBM channel and writes them in long bursts.
- `ShortCore` is a `#pragma HLS dataflow` region, so all these processes run concurrently, linked by FIFOs.

### D. Inside one engine: the fill, cycle by cycle
The reference streams in **one column per cycle**, alternating between the two pair streams (C-slow): even cycles
carry a stream-0 column, odd cycles a stream-1 column. Each pair occupies a fixed slot of 256 columns. Column 0
carries a **token** that resets the left-side state (H = 0, gap "not open") and switches the query. The last
column carries an **end-of-pair** mark that tells the bottom tracker to issue the walker job.

Each column passes through these registered stages at each PE row i:

| stage | what happens | key detail |
|---|---|---|
| query staging | the next pair's query bases are shifted into per-PE staging registers ahead of time (`qb`/`qn` rings, 3 bits: base + row-valid) | v4_qr: the shift-enable is a **register** decided one stream turn earlier |
| precompute s' | match/mismatch score `s` (query base vs reference base) and the clamp `max(s, −H(i−1, j−1))` (fixed-scoring form `s'' = max(s' − 2(o+e), 0)`) | H(i−1, j−1) comes from the **column carry** (running H), not from a PE register |
| cell stage 1 | `ci = vS + tx`, `cd = uS + ty` (2 small adds), 3 compares against s'', select `z`; direction bits | all fields are 2–4 bit unsigned offsets |
| cell stage 2 | new `vS`, `uS` (down to PE i+1), `tx`, `ty`, open/extend flags; the 4-bit pointer | the stage register that holds stream B while stage 1 holds stream A |
| column carry (DSP) | running H `ha + V` and relative best `~e + V`, 2 PEs per DSP48E2 (4 lanes) | the DSP output **is** the pipeline register |
| deskew + store | pointer delayed so a 32-row bank writes one 128-bit word per column; registered per-bank write (v4_fo) | address = {slot, column} in the stream's set |

**PE state** (per stream, two copies because of C-slow): own left values (vS, tx, I-flag), the values passed down
from the PE above (uS, ty, D-flag), stage-1 results, s'' and row-valid. All are a few bits each. Absolute H lives only
in the carry. Cost: **~72 LUT per PE** plus half a DSP.

**Column carry and bottom tracker (finding the best cell without a scanner):** with each column, two numbers travel
down the 256 PEs: the running absolute H of that column (`ha`, rebuilt by adding each PE's V) and the best H so far
in the column, stored relative to `ha` (`e`). PE i takes the best if its H is strictly larger and row i < query
length. That gives the tie rule "smallest row first". At the bottom, the **bottom tracker** keeps the best over all
columns of the pair ("smallest column first" on ties). At the end-of-pair column it issues the walker job
`{i*, j*, slot}`.

**Pointer store and double buffering:** 4 bits per cell. 256 rows = 8 banks of 32 rows; per column each bank writes
one 128-bit word (32 × 4 b). Each row is delayed by `2 × (31 − r)` cycles through a shift word so that a bank's 32
pointers land in the same column word. The store is organised as **2 sets (streams) × 4 slots × 256 columns**:
64 RAMB36 per engine. The fill writes pair n into slot (n mod 4) of its set while the walker reads an older slot.
Slots are released by credits (at most 3 outstanding per stream), so the fill can never overwrite a pair the walker
still needs.

### E. The walker (traceback)
- It starts at `{i*, j*}` and reads **64-row column packets** from the store, keeping 3 columns buffered.
- Each cycle it does **one traceback step**: read the 4-bit pointer of the current cell, follow the
  Match / Insertion / Deletion state machine (the extend bits decide whether a gap continues), and emit a 4-bit move
  code.
- The window is kept **aligned**: the current row's pointer is always the top nibble of the buffered column, so no
  64:1 read multiplexer sits in the step path. A move up shifts the column; a move left pops the next buffered
  column.
- It stops at row 0 or column 0. Paths are at most 2L = 512 codes.
- Two walkers per engine (one per stream) means the walkers together handle one path per pair at the fill's rate. Up
  to ~512 steps per pair are spread over 2 walkers and ~512 cycles of 2 interleaved streams, so traceback never
  stalls the fill.

### F. Timing of one pair, and why efficiency is 97.2 %
- A pair needs 256 columns. With C-slow, each stream advances one column every 2 cycles, and the two streams together
  fill the array every cycle. So an engine completes **one 256 × 256 pair per ~256 cycles on average**:
  16 engines × 237.3 MHz / ~263 cycles = 14.4 M pairs/s, matching the measured 14.41 M.
- The lost ~2.8 %: query staging and token handling between pairs, per-call start, and the last pair's drain. That is
  paid once per 3,125-pair batch, not per pair.

### G. Built-in correctness safety nets
- **Drop flag:** a sticky bit if a walker job FIFO write ever fails. It is reported to the host in `tb_i` bit 15.
- **csim gate (46 runs):** every normal run must match the Python reference exactly, and each **mutant** (a
  deliberately broken build: no clamp, wrong tie rule, no boundary reset, wrong scoring and so on) must be caught. This
  proves the tests can actually see those bugs.
- **cosim:** the RTL simulation must match too, with no deadlock across multiple calls.
- **On the card:** every run is compared pair by pair to `tools/swg_ref.py`. A throughput number is quoted only from
  an EXACT run.

---

## Part 3: What did not help, and why (also lessons)
| tried | outcome | lesson |
|---|---|---|
| v3_flat latency bound alone | −57 % FF, but −13 % clock | Fixing the schedule doesn't fix a long cell; change the math |
| v3_dsp (stage-2 adds in DSP mid-path) | −13 % fill, −9 % clock | A DSP in the middle of a path costs clock; make it the register |
| v4_ds2 (4-bit adds in DSP lanes) | +15 % LUT | Tiny adds are cheaper in fabric |
| v4_nb8 (8 engines per CU) | −1k LUT/engine, but 270–287 MHz | Shared I/O across 8 engines stretches wires; NB4 stays |
| v4_sp (fold the clamp further) | −0.6 % | Vivado had already folded it |
| v4_fifo (FIFOs as shift registers) | no saving, −10 % clock | |
| relaxed clock target (4.0 ns) | −0.3 % LUT | A slower clock buys no area, so aim high |
| 2 rows per PE | ~3 % estimated | Not worth the longer cell path |
| v4_ax (smaller AXI adapters) | no change | |

## Part 4: Glossary
- **Anti-diagonal / systolic array:** the PE chain computes cells along a moving diagonal, one column per PE per cycle.
- **C-slow:** run C independent problems interleaved through a C-stage-pipelined loop, to raise the clock without
  losing throughput.
- **Column carry:** a value that travels down the PE column with each reference base (here: running H and best H).
- **Difference PE:** a PE that stores small differences between neighbouring scores instead of absolute scores.
- **DSP48E2 SIMD:** splitting a DSP's 48-bit adder into independent narrow lanes.
- **Double buffering:** two pointer-store sets, so the fill writes one while traceback reads the other.
- **Fanout:** how many inputs one signal drives. A high fanout over long distances limits the clock; registering and
  replicating the signal fixes it.
- **hls::task:** a free-running HLS process, never started or stopped per call.
- **KB:** pairs per kernel call per engine; larger means overhead is paid less often.
- **OOC (out-of-context):** place and route of one CU alone, used to measure LUT per engine and Fmax before a 9-hour
  chip build.
- **SLR:** one of the U50's two silicon dies. Crossing between them is slow.
- **Walker:** the traceback unit. It reads pointers backwards from the best cell and emits the path.

## Part 5: From 944.6 to 1 TCUPS
- 16 engines need **~251 MHz** (+6 %). The chip's worst path is the words-FIFO full signal reaching the fill
  control: register it, the same pattern as steps 7 and 10. Then replicate the walker's `w_phase` (fanout 1,007) and
  floorplan each engine with pblocks (draft in `rw/rw_pblocks.tcl`).
- Beyond 16 engines, **BRAM** is the limit (90 % used, 64 per engine for pointer stores). The next steps are pointer
  stores in URAM, or a score-only fill with a separate traceback engine.
- End-to-end throughput (380 GCUPS) is limited by PCIe, not the kernel. The fixes there are overlapping copies with
  compute, 2-bit base packing and compressing the traceback output.

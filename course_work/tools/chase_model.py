#!/usr/bin/env python3
"""Timing model for overlapping traceback with the next fill in ONE store per block ("chasing" store), optionally
with one traceback (TB) engine shared by N staggered blocks. Replays the oracle's real traceback paths.

Store layout (DP-HLS rectangular, PE rows per strip): strip s = rows [s*PE, (s+1)*PE), W = L + PE - 1 wavefront
words per strip; cell (i, j) lives in strip i // PE, word t = j + (i % PE). The fill writes strip s word t at time
s*W + t after the fill starts.
Chasing: alignment k+1 maps its strip s to physical slot S-1-s (alternating per alignment), so it first overwrites
the slot alignment k's traceback reads first (k's last strip). The next fill may only write a word after the TB has
read it; the model delays the start of the next fill by the smallest amount that makes every write later than the
matching TB read (an upper bound on the cost of a real write/read interlock that stalls mid-fill).

Usage: chase_model.py oracle.txt L [--pe 128] [--limit N] [--io 2700]
oracle line: "<id> <score> <tb_i> <tb_j> 0 <stream>", stream: 2 diag, 1 left (j-1), 3 up (i-1), 0 end.
"""
import heapq
import sys

import numpy as np


def load_paths(path, L, PE, limit):
    S, W = L // PE, L + PE - 1
    out = []
    with open(path) as fh:
        for line in fh:
            p = line.split()
            i, j, st = int(p[2]), int(p[3]), p[5]
            mv = np.frombuffer(st.encode(), np.uint8) - 48
            mv = mv[: np.argmax(mv == 0)] if (mv == 0).any() else mv
            di = (mv == 2) | (mv == 3)
            dj = (mv == 2) | (mv == 1)
            ii = i - np.concatenate(([0], np.cumsum(di)[:-1]))
            jj = j - np.concatenate(([0], np.cumsum(dj)[:-1]))
            keep = (ii >= 0) & (jj >= 0)
            ii, jj = ii[keep], jj[keep]
            slot = ii // PE
            word = jj + ii % PE
            # time (relative to the next fill's start) at which the next alignment overwrites this word: its strip
            # S-1-slot is written in slot `slot`, at (S-1-slot)*W + word
            wtime = (S - 1 - slot) * W + word
            out.append((wtime.astype(np.int64), slot.astype(np.int64)))
            if limit and len(out) >= limit:
                break
    return out, S * W


def single_block(paths, fill, c, io):
    """One TB engine per block: per-alignment cycles without and with chasing."""
    base, chase, stalls = [], [], []
    for w, _ in paths:
        n = len(w)
        tb = n * c
        # TB starts when its fill ends (t=0); next fill starts at D; read n at n*c must precede write at D + w[n]
        D = max(0, int(np.max(np.arange(n) * c + 1 - w)))
        base.append(fill + tb + io)
        # steady state: next fill cannot finish before this TB is done either
        chase.append(max(fill + D, tb) + io)
        stalls.append(D)
    return np.mean(base), np.mean(chase), np.array(stalls)


def per_strip(paths, fill, c, io, S, W, K=64):
    """Interlock checked once per strip: the next fill may start strip s' (slot S-1-s') only after the traceback has
    left that slot (slots are visited in decreasing order). Also the pipeline tail of K alignments per call."""
    cyc, stalls = [], []
    for w, slot in paths:
        n = len(w)
        t = np.arange(n) * c
        D = 0
        for P in range(S):
            # exit time of slot P = time of the first read in a slot < P (or the end of the TB)
            later = np.nonzero(slot < P)[0]
            exit_t = t[later[0]] if len(later) else n * c
            if not (slot == P).any():
                continue
            sprime = S - 1 - P
            D = max(D, int(exit_t) - sprime * W)
        stalls.append(D)
        cyc.append(max(fill + D, n * c) + io)
    per = np.mean(cyc)
    tb_mean = np.mean([len(w) * c for w, _ in paths])
    per_call = ((K - 1) * per + fill + tb_mean + io) / K  # first fill and last TB do not overlap
    return per, per_call, np.array(stalls)


def shared(paths, fill, c, io, nblk, nalign=400, seed=1):
    """nblk blocks staggered by fill/nblk, one TB engine served first-come-first-served. Returns cycles/alignment/block."""
    rng = np.random.default_rng(seed)
    idx = rng.integers(0, len(paths), size=(nblk, nalign))
    engine_free = 0
    # event: (fill_end_time, block, k)
    ev = [(b * fill // nblk + fill, b, 0) for b in range(nblk)]
    heapq.heapify(ev)
    done = [0] * nblk
    tend = [0] * nblk
    while ev:
        F, b, k = heapq.heappop(ev)
        w = paths[idx[b, k]][0]
        n = len(w)
        S0 = max(F, engine_free)  # TB start
        engine_free = S0 + n * c
        # next fill may start at F + io; it must not overwrite before the TB reads: G + w[m] > S0 + m*c
        G = max(F + io, int(np.max(S0 + np.arange(n) * c + 1 - w)))
        done[b] += 1
        tend[b] = engine_free
        if k + 1 < nalign:
            heapq.heappush(ev, (G + fill, b, k + 1))
    T = max(tend)
    return T / nalign  # cycles per alignment per block (each block did nalign)


def main():
    path, L = sys.argv[1], int(sys.argv[2])
    arg = lambda k, d: type(d)(sys.argv[sys.argv.index(k) + 1]) if k in sys.argv else d
    PE, limit, io = arg("--pe", 128), arg("--limit", 4000), arg("--io", 2700)
    paths, fill = load_paths(path, L, PE, limit)
    steps = np.array([len(w) for w, _ in paths])
    print(f"L={L} PE={PE} pairs={len(paths)} fill={fill} cycles; TB steps mean {steps.mean():.0f} p99 {np.percentile(steps, 99):.0f}; io={io}")
    for c in (1, 2, 3):
        b, ch, st = single_block(paths, fill, c, io)
        print(f"  TB {c} cyc/step, own engine: no overlap {b:,.0f} -> chasing {ch:,.0f} cycles/aln "
              f"({b / ch:.3f}x); stall mean {st.mean():.0f}, p99 {np.percentile(st, 99):.0f}, max {st.max()}, "
              f"pairs with stall {np.mean(st > 0) * 100:.1f} %")
    S, W = L // PE, L + PE - 1
    for c in (1, 2, 3):
        b = np.mean([fill + len(w) * c + io for w, _ in paths])
        per, per_call, st = per_strip(paths, fill, c, io, S, W)
        print(f"  TB {c} cyc/step, per-strip interlock: {per:,.0f} cycles/aln ({b / per:.3f}x), with K=64 tail "
              f"{per_call:,.0f} ({b / per_call:.3f}x); stall mean {st.mean():.0f}, max {st.max()}")
    for c in (1, 2, 3):
        b = np.mean([fill + len(w) * c + io for w, _ in paths])
        row = []
        for nb in (1, 2, 4):
            cyc = shared(paths, fill, c, io, nb)
            row.append(f"{nb} blk/engine {cyc:,.0f} ({b / cyc:.3f}x)")
        print(f"  TB {c} cyc/step, shared + chasing: " + "; ".join(row))


if __name__ == "__main__":
    main()

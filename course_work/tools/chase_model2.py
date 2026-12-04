#!/usr/bin/env python3
"""Chasing-store timing model for the C = 4 + TB_TRIM=1 + TBWIN design (dphls_chase, notes/chase/NOTES.md).
Replaces tools/chase_model.py (C = 2, 3 cycles/step era).

Per block, per alignment:
  fill   = sum over strips j of (ceil((rl + lql_j - 1) / 4) + OF)        (Iterating_Wavefronts4, II = 1)
  TB     = steps (1 / cycle, TBWIN) + RS cycles per strip restart         (request -> reader -> ring -> first step)
Store: 16 slots of L/4 = 512 words (TRIM), exactly 8192 words, no spare slot.
Chasing schedule ("step-synchronous", what dphls_chase builds): one step = copy-in + [ fill(k) || TB(k-1) ] + out,
so a call of K batches runs K+1 steps (first: fill only, last: TB only). Alternating slot map: alignment k strip j
-> slot j (k even) or 15 - j (k odd). The fill may start writing strip j only after TB(k-1) has left the slot it
maps to (left = TB has requested a lower strip, or TB ended). TB(k-1) starts at the step start, as does fill(k).
The 4 blocks of a CU are step-synchronous (copy-in / out are per CU), so a step costs the max over its blocks.

Usage: chase_model2.py pairs.txt oracle.txt [--L 2048] [--pe 128] [--of 6] [--rs 12] [--io 1500] [--k 64] [--nb 4] [--wlat 4]
"""
import sys

import numpy as np

L, PE, C = 2048, 128, 4
S = L // PE


def set_shape(l, pe):
    global L, PE, S
    L, PE, S = l, pe, l // pe


def arg(k, d):
    return type(d)(sys.argv[sys.argv.index(k) + 1]) if k in sys.argv else d


def load(pairs_path, oracle_path):
    lens = []
    with open(pairs_path) as fh:
        for line in fh:
            p = line.split()
            lens.append((len(p[0]), len(p[1])))
    out = []
    with open(oracle_path) as fh:
        for n, line in enumerate(fh):
            p = line.split()
            i, j, st = int(p[2]), int(p[3]), p[5]
            mv = np.frombuffer(st.encode(), np.uint8) - 48
            mv = mv[: np.argmax(mv == 0)] if (mv == 0).any() else mv
            di = (mv == 2) | (mv == 3)
            ii = i - np.concatenate(([0], np.cumsum(di)[:-1]))
            ii = ii[ii >= 0]
            strips = ii // PE  # strip of each TB step (non-increasing)
            ql, rl = lens[n]
            out.append((ql, rl, strips))
    return out


def fill_strips(ql, rl, of):
    ns = (ql + PE - 1) // PE
    lq = [min(PE, ql - j * PE) for j in range(ns)]
    return np.array([-(-(rl + q - 1) // C) + of for q in lq])


def tb_profile(strips, rs):
    """per strip visited: (strip, enter time, leave time) with the TB starting at 0."""
    t = 0
    prof = []
    if len(strips) == 0:
        return prof, 0
    cur = strips[0]
    cnt = 0
    for s in list(strips) + [-1]:
        if s != cur:
            prof.append((cur, t, t + rs + cnt))
            t += rs + cnt
            cur, cnt = s, 0
        cnt += 1
    return prof, t


def chase_block(prev, cur, parity, of, rs, wlat):
    """fill(cur) || TB(prev) in one step; returns (step time, fill stall)."""
    fs = fill_strips(cur[0], cur[1], of)
    if prev is None:
        return fs.sum(), 0
    prof, tbt = tb_profile(prev[2], rs)
    # slot of prev's strip s: s if prev parity even else 15 - s; cur strip j -> slot j if cur parity even else 15 - j
    ppar = 1 - parity
    free = {}
    for s, t0, t1 in prof:
        free[s if ppar == 0 else S - 1 - s] = t1  # left at t1 (next request) — a later visit never happens
    occupied_by_prev = set()
    nsp = (prev[0] + PE - 1) // PE
    for s in range(nsp):
        occupied_by_prev.add(s if ppar == 0 else S - 1 - s)
    t = 0
    stall = 0
    for j, fj in enumerate(fs):
        sl = j if parity == 0 else S - 1 - j
        if sl in occupied_by_prev:
            ft = free.get(sl, tbt)  # never visited -> freed at TB end
            if ft + wlat > t:
                stall += ft + wlat - t
                t = ft + wlat
        t += fj
    return max(t, tbt), stall


def main():
    set_shape(arg("--L", 2048), arg("--pe", 128))
    data = load(sys.argv[1], sys.argv[2])
    of, rs, io, K, nb, wlat = arg("--of", 6), arg("--rs", 12), arg("--io", 1500), arg("--k", 64), arg("--nb", 4), arg("--wlat", 4)
    rng = np.random.default_rng(1)
    fills = np.array([fill_strips(q, r, of).sum() for q, r, _ in data])
    tbs = np.array([tb_profile(st, rs)[1] for _, _, st in data])
    steps = np.array([len(st) for _, _, st in data])
    print(f"pairs {len(data)}: fill mean {fills.mean():,.0f}, TB mean {tbs.mean():,.0f} (steps {steps.mean():,.0f} + "
          f"restarts), io {io}, K {K}, NB {nb}, OF {of}, RS {rs}")
    ncall = 60
    base_t, chase_t, stalls = 0.0, 0.0, []
    for c in range(ncall):
        idx = rng.integers(0, len(data), size=(nb, K))
        # no overlap: per batch, max over blocks of fill + TB, plus io
        for k in range(K):
            base_t += max(fills[idx[b, k]] + tbs[idx[b, k]] for b in range(nb)) + io
        # chasing: K + 1 steps
        for k in range(K + 1):
            worst = 0
            for b in range(nb):
                cur = data[idx[b, k]] if k < K else None
                prev = data[idx[b, k - 1]] if k > 0 else None
                if cur is None:
                    tt = tb_profile(prev[2], rs)[1]
                else:
                    tt, st = chase_block(prev, cur, k & 1, of, rs, wlat)
                    if prev is not None:
                        stalls.append(st)
                worst = max(worst, tt)
            chase_t += worst + (io if k < K else io / 2)  # last step: out only
    n = ncall * K
    stalls = np.array(stalls)
    print(f"  no overlap {base_t / n:,.0f} cycles/aln; chasing {chase_t / n:,.0f} ({base_t / chase_t:.3f}x); "
          f"fill stall mean {stalls.mean():.0f}, p99 {np.percentile(stalls, 99):.0f}, max {stalls.max():.0f}, "
          f"pairs stalled {np.mean(stalls > 0) * 100:.1f} %")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Host-side trim of the stock DP-HLS local_affine traceback to a true Smith-Waterman-Gotoh alignment, checked
against an independent SWG score (written here, not shared with tools/swg_ref.py).

Stock never writes its stop pointer, so the hardware path runs from the max cell to row/column 0. Any path segment
ending at the max cell scores <= H(max) (H is the best local alignment ending there), with equality at the true local
start. So the trim keeps the suffix (towards the max cell) with the largest affine score; among ties the shortest one,
i.e. the first zero met walking back from the max cell, as in standard SW.

Usage: swg_trim_check.py pairs.txt hw_kernel.txt[.gz] [--limit N] [--pen "match mismatch open extend"]
(notes/swg_diff copy of notes/local_affine/swg_trim_check.py: penalties parametrised with --pen, default 2 -3 -2 -1;
 swg_score takes them as arguments; the trim logic is unchanged.)
Stream digits (max cell -> edge): 2 diag, 1 left (ref only), 3 up (query only), 4 state change, 0 end.
Scoring: match 2, mismatch -3, gap of length k costs (open + extend) + (k - 1) * extend = -3 - (k - 1).
"""
import gzip
import sys

import numpy as np
from numba import njit

PEN = (2, -3, -2, -1)


@njit(cache=True)
def swg_score(q, r, MATCH, MISMATCH, OPEN, EXT):
    """Gotoh local alignment score; independent of the kernel's tie rules."""
    n, m = len(q), len(r)
    NEG = -10 ** 9
    Hp = np.zeros(m + 1, np.int64)
    Dp = np.full(m + 1, NEG, np.int64)
    best = 0
    for i in range(1, n + 1):
        Hc = np.zeros(m + 1, np.int64)
        I = NEG
        for j in range(1, m + 1):
            I = max(Hc[j - 1] + OPEN + EXT, I + EXT)
            D = max(Hp[j] + OPEN + EXT, Dp[j] + EXT)
            Dp[j] = D
            s = MATCH if q[i - 1] == r[j - 1] else MISMATCH
            h = max(0, Hp[j - 1] + s, I, D)
            Hc[j] = h
            if h > best:
                best = h
        Hp = Hc
    return best


def trim(q, r, ti, tj, stream, pen=None):
    """Return (score, start_i, start_j, n_steps_kept, n_steps_total) of the trimmed path."""
    MATCH, MISMATCH, OPEN, EXT = pen if pen is not None else PEN
    i, j = ti, tj
    steps = []  # backward order: (type, i, j) of the cell consumed
    for c in stream:
        if c == "0":
            break
        if c == "4":
            continue
        if c == "2":
            steps.append(("M", i, j)); i -= 1; j -= 1
        elif c == "1":
            steps.append(("I", i, j)); j -= 1
        elif c == "3":
            steps.append(("D", i, j)); i -= 1
        else:
            raise ValueError(c)
    f = steps[::-1]  # forward order
    cost = []
    for k, (t, a, b) in enumerate(f):
        if t == "M":
            cost.append(MATCH if q[a] == r[b] else MISMATCH)
        else:
            run_start = k == 0 or f[k - 1][0] != t
            cost.append(EXT + (OPEN if run_start else 0))
    suf = 0
    best, best_c = 0, len(f)  # empty suffix scores 0
    for c in range(len(f) - 1, -1, -1):
        suf += cost[c]
        cut_ok = f[c][0] == "M" or c == 0 or f[c - 1][0] != f[c][0]
        # a suffix starting mid-gap-run would need its open cost added back
        val = suf if (f[c][0] == "M" or c == 0 or f[c - 1][0] != f[c][0]) else suf + OPEN
        if cut_ok and val > best:
            best, best_c = val, c
    si, sj = (f[best_c][1], f[best_c][2]) if best_c < len(f) else (ti, tj)
    return best, si, sj, len(f) - best_c, len(f)


def main():
    pairs, hw = sys.argv[1], sys.argv[2]
    limit = int(sys.argv[sys.argv.index("--limit") + 1]) if "--limit" in sys.argv else None
    pen = tuple(int(x) for x in sys.argv[sys.argv.index("--pen") + 1].split()) if "--pen" in sys.argv else PEN
    P = [l.split() for l in open(pairs)]
    op = gzip.open if hw.endswith(".gz") else open
    n = bad = 0
    kept = tot = 0
    worst = []
    with op(hw, "rt") as fh:
        for line in fh:
            parts = line.split()
            pid, ti, tj, stream = int(parts[0]), int(parts[2]), int(parts[3]), parts[5]
            q, r = P[pid]
            score, si, sj, k, t = trim(q, r, ti, tj, stream, pen)
            qa = np.frombuffer(q.encode(), np.uint8); ra = np.frombuffer(r.encode(), np.uint8)
            ref = swg_score(qa, ra, *pen)
            n += 1; kept += k; tot += t
            if score != ref:
                bad += 1
                if len(worst) < 5:
                    worst.append((pid, score, ref, ti, tj, si, sj))
            if limit and n >= limit:
                break
    print(f"{hw.split('/')[-1]} pen {pen}: pairs {n}, trimmed score != independent SWG score: {bad}; "
          f"steps kept {kept}/{tot} ({100 * kept / max(tot, 1):.1f} %)")
    for w in worst:
        print("  mismatch pid=%d trimmed=%d ref=%d end=(%d,%d) start=(%d,%d)" % w)


if __name__ == "__main__":
    main()

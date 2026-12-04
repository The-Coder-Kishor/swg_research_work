#!/usr/bin/env python3
"""Independent reference for dphls_semiglobal_affine/kernels/semi_global_affine (semi-global short-long Gotoh affine).

Same recurrence, pointer encoding, traceback FSM and score wrapping as tools/affine_ref.py (which mirrors DP-HLS
global_affine literally; read its header), with the semi-global short-long boundary conditions:
  * row -1: H(-1, j) = 0, I(-1, j) = 0 (never read), D(-1, j) = NINF;   column -1: as global affine,
    H(i, -1) = open + (i+1)*extend, I(i, -1) = NINF, D(i, -1) = 0;   corner H(-1,-1) = 0.
  * traceback start: (Q-1, j*) with j* the smallest j attaining the maximum of H over the last row (strict '>' in
    wavefront order in the PE holding row Q-1). --tie last (largest j) exists only for the mutation test.
  * the FSM starts from the start cell's direction bits (StateInit) and stops after emitting at row 0 or column 0.
Output line (format of dphls_semiglobal_affine/tb/tb_semiglobal_affine.cpp): "<id> 0 <tb_i> <tb_j> <full> <stream>"
(full = 1 if the stream does not fit the MAXQ+MAXR buffer; such pairs are flagged, never compared).

CLI:
  semiglobal_affine_ref.py gen    --kind map|sgtie|sgedge|mix|full|pbsim|edge|affedge --n N --maxlen L --seed S -o pairs.txt
  semiglobal_affine_ref.py oracle pairs.txt -o ref.txt --maxlen L [--match 2 --mismatch -3 --open -2 --extend -1
                                  --int-bits 16] [--tie dphls|last] [--stats f]
  semiglobal_affine_ref.py compare ref.txt kernel.txt     # exact (tb_i, tb_j, full, stream); prints mismatches=
  semiglobal_affine_ref.py selftest                       # numba core vs plain python
"""
import argparse
import os
import random
import sys
from multiprocessing import Pool

import numpy as np
from numba import njit

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nw_ref  # noqa: E402
import affine_ref  # noqa: E402  (affedge generator)
import semiglobal_ref  # noqa: E402  (map / sgtie / sgedge generators)


def generate(kind, n, maxlen, seed):
    if kind == "affedge":
        return affine_ref.generate(kind, n, maxlen, seed)
    return semiglobal_ref.generate(kind, n, maxlen, seed)


@njit(cache=True)
def _wrap(v, ib):
    span = 1 << ib
    half = 1 << (ib - 1)
    return ((v + half) % span) - half


@njit(cache=True)
def sga_core(q, r, match, mismatch, opn, ext, ninf, ib, tie_last, cap, out):
    Q, R = q.shape[0], r.shape[0]
    H = np.zeros((Q + 1, R + 1), np.int64)
    I = np.zeros((Q + 1, R + 1), np.int64)
    D = np.zeros((Q + 1, R + 1), np.int64)
    P = np.zeros((Q + 1, R + 1), np.int64)
    for j in range(1, R + 1):
        H[0, j] = 0
        I[0, j] = 0
        D[0, j] = ninf
    g = opn
    for i in range(1, Q + 1):
        g = _wrap(g + ext, ib)
        H[i, 0] = g
        I[i, 0] = ninf
        D[i, 0] = 0
    for i in range(1, Q + 1):
        for j in range(1, R + 1):
            io = _wrap(H[i, j - 1] + opn + ext, ib)
            ie = _wrap(I[i, j - 1] + opn, ib)
            do = _wrap(H[i - 1, j] + opn + ext, ib)
            de = _wrap(D[i - 1, j] + opn, ib)
            iob = io > ie
            dob = do > de
            iv = io if iob else ie
            dv = do if dob else de
            m = _wrap(H[i - 1, j - 1] + (match if q[i - 1] == r[j - 1] else mismatch), ib)
            mx = iv if iv > dv else dv
            mx = mx if mx > m else m
            I[i, j] = iv
            D[i, j] = dv
            H[i, j] = mx
            if mx == iv:
                d = 1
            elif mx == dv:
                d = 3
            else:
                d = 2
            P[i, j] = d + (0 if iob else 4) + (0 if dob else 8)
    best = H[Q, 1]
    bj = 0
    ntie = 1
    for j in range(1, R):
        v = H[Q, j + 1]
        if v > best:
            best = v
            bj = j
            ntie = 1
        elif v == best:
            ntie += 1
            if tie_last:
                bj = j
    rr, c = Q - 1, bj
    d0 = P[rr + 1, c + 1] & 3
    state = 0 if d0 == 2 else (2 if d0 == 3 else 1)
    n = 0
    nnull = 0
    while True:
        p = P[rr + 1, c + 1]
        if state == 0:
            d = p & 3
            if d == 2:
                nav = 2
            elif d == 3:
                state = 2
                nav = 4
            else:
                state = 1
                nav = 4
        elif state == 2:
            nav = 3
            if (p >> 3) & 1 == 0:
                state = 0
        else:
            nav = 1
            if (p >> 2) & 1 == 0:
                state = 0
        if nav == 4:
            nnull += 1
        if n < cap + 8:
            out[n] = nav
        n += 1
        if rr <= 0 or c <= 0:
            break
        if nav == 1:
            c -= 1
        elif nav == 3:
            rr -= 1
        elif nav == 2:
            rr -= 1
            c -= 1
    return best, Q - 1, bj, n, ntie, nnull, (1 if rr == 0 and c > 0 else 0)


def align(q, r, sc=(2, -3, -2, -1), ib=16, ninf=-30000, tie="dphls", cap=4096):
    qa = np.frombuffer(q.encode(), np.uint8).astype(np.int64)
    ra = np.frombuffer(r.encode(), np.uint8).astype(np.int64)
    out = np.zeros(cap + 8, np.int64)
    s, bi, bj, n, nt, nn, er = sga_core(qa, ra, sc[0], sc[1], sc[2], sc[3], ninf, ib, tie == "last", cap, out)
    full = 1 if n + 1 > cap else 0
    st = "".join(str(int(x)) for x in out[:min(n, cap)]) + ("" if full else "0")
    return s, bi, bj, full, st, nt, nn, er


def _work(args):
    base, chunk, sc, ib, ninf, tie, cap = args
    return [(base + k,) + align(q, r, sc, ib, ninf, tie, cap) + (len(q) * len(r), len(r)) for k, (q, r) in enumerate(chunk)]


def parse(path):
    d = {}
    with open(path) as f:
        for l in f:
            t = l.split()
            if t:
                d[int(t[0])] = (int(t[2]), int(t[3]), int(t[4]), t[5] if len(t) > 5 else "")
    return d


def compare(a, b, max_report=8):
    A, B = parse(a), parse(b)
    bad = [i for i, v in A.items() if v[2] == 0 and B.get(i) != v]
    ovf = sum(1 for v in A.values() if v[2])
    print(f"pairs={len(A)} other_lines={len(B)} mismatches={len(bad)} overflow_excluded={ovf}")
    for i in bad[:max_report]:
        print(f"  MISMATCH id={i}\n    {a}: {A[i]}\n    {b}: {B.get(i)}")
    return len(bad)


def py_align(q, r, sc=(2, -3, -2, -1), ninf=-30000):
    """Plain python, no wrapping (selftest at small L where nothing wraps)."""
    m_, x_, o_, e_ = sc
    Q, R = len(q), len(r)
    H = [[0] * (R + 1) for _ in range(Q + 1)]
    I = [[0] * (R + 1) for _ in range(Q + 1)]
    D = [[0] * (R + 1) for _ in range(Q + 1)]
    P = [[0] * (R + 1) for _ in range(Q + 1)]
    for j in range(1, R + 1):
        D[0][j] = ninf
    for i in range(1, Q + 1):
        H[i][0] = o_ + i * e_
        I[i][0] = ninf
    for i in range(1, Q + 1):
        for j in range(1, R + 1):
            io, ie = H[i][j - 1] + o_ + e_, I[i][j - 1] + o_
            do, de = H[i - 1][j] + o_ + e_, D[i - 1][j] + o_
            I[i][j] = io if io > ie else ie
            D[i][j] = do if do > de else de
            m = H[i - 1][j - 1] + (m_ if q[i - 1] == r[j - 1] else x_)
            H[i][j] = max(max(I[i][j], D[i][j]) if I[i][j] > D[i][j] else D[i][j], m)
            d = 1 if H[i][j] == I[i][j] else (3 if H[i][j] == D[i][j] else 2)
            P[i][j] = d + (0 if io > ie else 4) + (0 if do > de else 8)
    last = H[Q][1:]
    bj = last.index(max(last))
    rr, c, s = Q - 1, bj, ""
    d0 = P[rr + 1][c + 1] & 3
    st = 0 if d0 == 2 else (2 if d0 == 3 else 1)
    while True:
        p = P[rr + 1][c + 1]
        if st == 0:
            nav = 2 if p & 3 == 2 else 4
            if p & 3 == 3:
                st = 2
            elif p & 3 == 1:
                st = 1
        elif st == 2:
            nav = 3
            st = 2 if (p >> 3) & 1 else 0
        else:
            nav = 1
            st = 1 if (p >> 2) & 1 else 0
        s += str(nav)
        if rr <= 0 or c <= 0:
            break
        if nav == 1:
            c -= 1
        elif nav == 3:
            rr -= 1
        elif nav == 2:
            rr, c = rr - 1, c - 1
    return Q - 1, bj, s + "0"


def selftest():
    pairs = generate("map", 300, 40, 3) + generate("sgtie", 150, 40, 4) + generate("affedge", 60, 40, 5)
    bad = sum(1 for q, r in pairs if (lambda a: (a[1], a[2], a[4]))(align(q, r)) != py_align(q, r))
    print(f"selftest: {len(pairs)} pairs, {bad} disagreements between numba and plain-python cores")
    return bad == 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    g = sub.add_parser("gen")
    g.add_argument("--kind", default="map"); g.add_argument("--n", type=int, default=1000)
    g.add_argument("--maxlen", type=int, default=256); g.add_argument("--seed", type=int, default=1)
    g.add_argument("-o", required=True)
    o = sub.add_parser("oracle")
    o.add_argument("pairs"); o.add_argument("-o", required=True); o.add_argument("--maxlen", type=int, required=True)
    o.add_argument("--match", type=int, default=2); o.add_argument("--mismatch", type=int, default=-3)
    o.add_argument("--open", type=int, default=-2); o.add_argument("--extend", type=int, default=-1)
    o.add_argument("--int-bits", type=int, default=16); o.add_argument("--ninf", type=int, default=None)
    o.add_argument("--tie", choices=["dphls", "last"], default="dphls"); o.add_argument("--pe", type=int, default=0)
    o.add_argument("--stats")
    c = sub.add_parser("compare")
    c.add_argument("a"); c.add_argument("b")
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "gen":
        nw_ref.write_pairs(generate(a.kind, a.n, a.maxlen, a.seed), a.o)
    elif a.cmd == "oracle":
        ninf = a.ninf if a.ninf is not None else (-30000 if a.int_bits >= 16 else -1024)
        pairs = nw_ref.read_pairs(a.pairs)
        sc = (a.match, a.mismatch, a.open, a.extend)
        jobs = min(len(os.sched_getaffinity(0)), 16)
        per = max(1, -(-len(pairs) // (jobs * 4)))
        align("A", "A")
        tasks = [(i, pairs[i:i + per], sc, a.int_bits, ninf, a.tie, 2 * a.maxlen) for i in range(0, len(pairs), per)]
        with Pool(jobs) as p:
            res = [x for part in p.imap(_work, tasks) for x in part]
        with open(a.o, "w") as f:
            for (i, s, bi, bj, full, st, *_r) in res:
                f.write(f"{i} 0 {bi} {bj} {full} {st}\n")
        summ = (f"pairs={len(res)} cells={sum(x[9] for x in res)} tied_lastrow_max_pairs={sum(1 for x in res if x[6] > 1)} "
                f"start_before_last_col={sum(1 for x in res if x[3] < x[10] - 1)} null_steps={sum(x[7] for x in res)} "
                f"end_on_row0_with_j>0={sum(x[8] for x in res)} overflow={sum(x[4] for x in res)} "
                f"score_range=[{min(x[1] for x in res)},{max(x[1] for x in res)}] "
                f"multi_chunk_pairs(PE={a.pe})={sum(1 for p in pairs if a.pe and len(p[0]) > a.pe)}")
        print(summ)
        if a.stats:
            open(a.stats, "w").write(summ + "\n")
    elif a.cmd == "compare":
        sys.exit(1 if compare(a.a, a.b) else 0)
    elif a.cmd == "selftest":
        sys.exit(0 if selftest() else 1)


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Independent Gotoh reference for the DP-HLS global_affine kernel (ternary-packing study, IDEAS.md #4).

Mirrors third_party/DP-HLS/kernels/global_affine/kernel_global_affine.cpp literally (do not "fix" it):
  layers: 0 = I (horizontal, from left), 1 = H/M (main), 2 = D (vertical, from up)
  I(i,j) = Iopen > Iext ? Iopen : Iext,  Iopen = H(i,j-1) + open + extend,  Iext = I(i,j-1) + open
  D(i,j) = Dopen > Dext ? Dopen : Dext,  Dopen = H(i-1,j) + open + extend,  Dext = D(i-1,j) + open
  M      = H(i-1,j-1) + (q==r ? match : mismatch)
  H      = max(I > D ? I : D, M)
  pointer bits[1:0] = LEFT(1) if H==I, else UP(3) if H==D, else DIAG(2)   (tie order LEFT > UP > DIAG)
  bit 2 (TB_IMAT) = !(Iopen > Iext)  (ties -> extend),  bit 3 (TB_DMAT) = !(Dopen > Dext)
  boundary (Helper::InitCol/InitRow): H(i,0) = open + i*extend, I(i,0) = NINF, D(0,j) = NINF,
      H(0,j) = open + j*extend, corner H(0,0) = 0 (align.cpp sets the corner score vector to 0).
  NOTE: the boundary gap cost (open + k*extend) differs from the interior one ((open+extend) + (k-1)*open)
  unless open == extend; that is DP-HLS's behaviour and it is reproduced as is.
  Scores are ap_fixed<16, IB> (IB = 14, or 16 under -DLONG_TILE): every assignment to type_t wraps.
Traceback FSM (Traceback::TracebackFixedSize + GlobalAffine::Traceback::StateInit/StateMapping):
  start at (Q-1, R-1) (0-indexed), state from bits[1:0]; each step reads the cell, emits a tbr_t
  (1 INS, 2 MMI, 3 DEL, 4 NULL = state switch without moving), and stops after emitting at row 0 or column 0;
  then AL_END (0). The kernel buffer holds MAXQ+MAXR entries; longer streams overflow (flagged, not compared).

Checks implemented:
  (a) exact equality of (tb_i, tb_j, stream) with a kernel output file;
  (b) tie-rule-independent optimality: every emitted step of the KERNEL's stream is consistent with the DP
      values (H/I/D at each visited cell equals the value of the predecessor chosen + the step cost), i.e. the
      kernel's path is an optimal Gotoh path. Also reports the optimal score H(Q,R) per pair.

CLI:
  affine_ref.py gen --kind mix|full|edge|affedge --n N --maxlen L --seed S -o pairs.txt
  affine_ref.py check pairs.txt kernel.txt --maxlen L [--match 3 --mismatch -1 --open -1 --extend -1 --int-bits 14]
  affine_ref.py same a.txt b.txt          # exact line-by-line comparison of two kernel outputs
"""
import argparse
import os
import random
import sys
from multiprocessing import Pool

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nw_ref  # read-only reuse of the linear study's dataset generator

try:
    from numba import njit
except ImportError:  # pure-python fallback (slow)
    def njit(*a, **k):
        if a and callable(a[0]):
            return a[0]
        return lambda f: f


@njit(cache=True)
def _wrap(v, ib):
    span = 1 << ib
    half = 1 << (ib - 1)
    return ((v + half) % span) - half


@njit(cache=True)
def fill(q, r, match, mismatch, opn, ext, ninf, ib):
    Q, R = q.shape[0], r.shape[0]
    H = np.zeros((Q + 1, R + 1), np.int64)
    I = np.zeros((Q + 1, R + 1), np.int64)
    D = np.zeros((Q + 1, R + 1), np.int64)
    P = np.zeros((Q + 1, R + 1), np.int64)
    g = opn
    for j in range(1, R + 1):
        g = _wrap(g + ext, ib)
        H[0, j] = g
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
    return H, I, D, P


@njit(cache=True)
def traceback(P, Q, R, cap):
    out = np.zeros(cap + 8, np.int64)
    n = 0
    r, c = Q - 1, R - 1
    d0 = P[r + 1, c + 1] & 3
    state = 0 if d0 == 2 else (2 if d0 == 3 else 1)  # MM=0 INS=1 DEL=2
    while True:
        p = P[r + 1, c + 1]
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
        if n < cap + 8:
            out[n] = nav
        n += 1
        if r <= 0 or c <= 0:
            break
        if nav == 1:
            c -= 1
        elif nav == 3:
            r -= 1
        elif nav == 2:
            r -= 1
            c -= 1
    return out, n


def _enc(s):
    return np.frombuffer(s.encode(), np.uint8).copy()


def _check_path(stream, H, I, D, q, r, sc, ib):
    """Tie-independent optimality: replay `stream` (kernel output, without the final 0) on the DP values.
    Every step must be consistent with the optimum: a step taken out of layer X at cell c requires X(c) to equal
    the predecessor's value plus that step's cost. The next symbol disambiguates extend (same gap symbol follows)
    from open (anything else); at the stop cell either is accepted."""
    match, mismatch, opn, ext = sc
    w = lambda v: ((v + (1 << (ib - 1))) % (1 << ib)) - (1 << (ib - 1))
    i, j = len(q), len(r)  # 1-indexed cell
    first = int(stream[0]) if stream else -1
    st = 1 if first == 1 else 2 if first == 3 else 0  # StateInit
    if (st == 1 and H[i, j] != I[i, j]) or (st == 2 and H[i, j] != D[i, j]):
        return False
    for k, ch in enumerate(stream):
        nav = int(ch)
        last = (i - 1 <= 0 or j - 1 <= 0)
        nxt = int(stream[k + 1]) if k + 1 < len(stream) else -1
        if last and k != len(stream) - 1:
            return False
        if nav == 4:
            if st != 0:
                return False
            if last:
                return H[i, j] == I[i, j] or H[i, j] == D[i, j]
            if nxt == 1:
                st = 1
            elif nxt == 3:
                st = 2
            else:
                return False
            if H[i, j] != (I if st == 1 else D)[i, j]:
                return False
        elif nav == 2:
            if st != 0 or H[i, j] != w(H[i - 1, j - 1] + (match if q[i - 1] == r[j - 1] else mismatch)):
                return False
            i, j = i - 1, j - 1
        elif nav == 1 or nav == 3:
            if (nav == 1) != (st == 1) or (nav == 3) != (st == 2):
                return False
            X = I if nav == 1 else D
            pi, pj = (i, j - 1) if nav == 1 else (i - 1, j)
            ok_ext = X[i, j] == w(X[pi, pj] + opn)
            ok_open = X[i, j] == w(H[pi, pj] + opn + ext)
            if last:
                if not (ok_ext or ok_open):
                    return False
            elif nxt == nav:
                if not ok_ext:
                    return False
            else:
                if not ok_open:
                    return False
                st = 0
            i, j = pi, pj
        else:
            return False
        if last:
            return True
    return False


def _one(args):
    idx, q, r, sc, ib, ninf, cap, kline = args
    H, I, D, P = fill(_enc(q), _enc(r), sc[0], sc[1], sc[2], sc[3], ninf, ib)
    out, n = traceback(P, len(q), len(r), cap)
    overflow = n + 1 > cap
    exp = "".join(str(int(x)) for x in out[:n]) + "0"
    res = dict(id=idx, score=int(H[len(q), len(r)]), overflow=overflow, exp=exp)
    if kline is not None:
        t = kline.split()
        ktbi, ktbj, kfull, kst = int(t[2]), int(t[3]), int(t[4]), t[5]
        res["exact"] = (not overflow) and kfull == 0 and (ktbi, ktbj, kst) == (len(q) - 1, len(r) - 1, exp)
        res["optimal"] = (not overflow) and kfull == 0 and kst.endswith("0") and \
            _check_path(kst[:-1], H, I, D, q, r, sc, ib)
    return res


def check(pairs_path, kernel_path, maxlen, sc, ib, ninf, jobs=None, max_report=10):
    pairs = nw_ref.read_pairs(pairs_path)
    klines = {}
    with open(kernel_path) as f:
        for l in f:
            if l.strip():
                klines[int(l.split()[0])] = l
    cap = 2 * maxlen
    work = [(i, q, r, sc, ib, ninf, cap, klines.get(i)) for i, (q, r) in enumerate(pairs)]
    with Pool(jobs or min(len(os.sched_getaffinity(0)), 16)) as p:
        res = p.map(_one, work, chunksize=8)
    ov = [x for x in res if x["overflow"]]
    comp = [x for x in res if not x["overflow"]]
    missing = [x["id"] for x in comp if "exact" not in x]
    nexact = sum(1 for x in comp if x.get("exact"))
    nopt = sum(1 for x in comp if x.get("optimal"))
    bad = [x for x in comp if not x.get("exact") or not x.get("optimal")]
    nnull = sum(x["exp"].count("4") for x in comp)
    print(f"pairs={len(res)} compared={len(comp)} overflow_excluded={len(ov)} missing={len(missing)} "
          f"exact_match={nexact} optimal_path={nopt} mismatches={len(bad)} null_steps={nnull} "
          f"score_range=[{min(x['score'] for x in res)},{max(x['score'] for x in res)}]")
    for x in bad[:max_report]:
        print(f"  MISMATCH id={x['id']} exact={x.get('exact')} optimal={x.get('optimal')}\n    ref   : {x['exp']}\n"
              f"    kernel: {klines.get(x['id'], '').strip()}")
    return len(bad) + len(missing)


def same(a, b):
    la = [l.rstrip("\n") for l in open(a) if l.strip()]
    lb = [l.rstrip("\n") for l in open(b) if l.strip()]
    nb = sum(1 for x, y in zip(la, lb) if x != y) + abs(len(la) - len(lb))
    print(f"lines={len(la)}/{len(lb)} differing={nb}")
    return nb


def affine_edges(m, rng):
    """Edge cases aimed at the affine FSM: long single gaps (I/D extend chains), gap at either end, identical."""
    E = list(nw_ref.edge_cases(m))
    base = "".join(rng.choice("ACGT") for _ in range(m))
    for k in (1, 2, 5, m // 8, m // 4, m // 2):
        cut = rng.randint(0, m - k)
        E.append((base[:cut] + base[cut + k:], base))           # deletion block of length k
        E.append((base, base[:cut] + base[cut + k:]))           # insertion block
        E.append((base[k:], base))                               # leading gap
        E.append((base, base[:m - k]))                           # trailing gap
    E.append((base, base))                                       # identical
    E.append((base[: m // 2] + base[3 * m // 4:], base[: m // 4] + base[m // 2:]))  # gaps on both sides
    E.append(("A" * m, "A" * (m // 3)))                          # homopolymer, tie-heavy gap placement
    E.append(("ACGT" * (m // 4), "ACGTACGT" * (m // 16)))
    return [(q, r) for q, r in E if 1 <= len(q) <= m and 1 <= len(r) <= m]


def generate(kind, n, maxlen, seed):
    rng = random.Random(seed)
    if kind == "affedge":
        E = affine_edges(maxlen, rng)
        out = []
        while len(out) < n:
            out.extend(E)
            E = affine_edges(maxlen, rng)  # new random base each round
        return out[:max(n, len(E))]
    return nw_ref.generate(kind, n, maxlen, seed)


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd")
    g = sub.add_parser("gen")
    g.add_argument("--kind", default="mix", choices=["mix", "full", "pbsim", "edge", "affedge"])
    g.add_argument("--n", type=int, default=1000)
    g.add_argument("--maxlen", type=int, default=256)
    g.add_argument("--seed", type=int, default=1)
    g.add_argument("-o", required=True)
    c = sub.add_parser("check")
    c.add_argument("pairs")
    c.add_argument("kernel")
    c.add_argument("--maxlen", type=int, required=True)
    c.add_argument("--match", type=int, default=3)
    c.add_argument("--mismatch", type=int, default=-1)
    c.add_argument("--open", type=int, default=-1)
    c.add_argument("--extend", type=int, default=-1)
    c.add_argument("--int-bits", type=int, default=14)
    c.add_argument("--ninf", type=int, default=None)
    s = sub.add_parser("same")
    s.add_argument("a")
    s.add_argument("b")
    a = ap.parse_args()
    if a.cmd == "gen":
        nw_ref.write_pairs(generate(a.kind, a.n, a.maxlen, a.seed), a.o)
    elif a.cmd == "check":
        ninf = a.ninf if a.ninf is not None else (-30000 if a.int_bits >= 16 else -1024)
        sys.exit(1 if check(a.pairs, a.kernel, a.maxlen, (a.match, a.mismatch, a.open, a.extend), a.int_bits, ninf) else 0)
    elif a.cmd == "same":
        sys.exit(1 if same(a.a, a.b) else 0)
    else:
        ap.print_help()


if __name__ == "__main__":
    main()

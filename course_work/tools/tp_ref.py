#!/usr/bin/env python3
"""Independent reference for DP-HLS global_two_piece_affine (two-piece study, notes/twopiece/RESULTS.md).

Mirrors third_party/DP-HLS/compile_configs/global_two_piece_affine/design/kernel_global_two_piece_affine.cpp
literally (do not "fix" it):
  layers 0 I (left), 1 H (main), 2 D (up), 3 I' (long, left), 4 D' (long, up)
  I  = (H_l + o + e)   < (I_l + e)    ? extend (bit3) : open      (tie -> open)
  D  = (H_u + o + e)   < (D_u + e)    ? extend (bit5) : open
  I' = (H_l + lo + le) < (I'_l + le)  ? extend (bit4) : open
  D' = (H_u + lo + le) < (D'_u + le)  ? extend (bit6) : open
  M  = H_d + (q==r ? match : mismatch);  H = max(M, I, D, I', D')
  dir bits[2:0]: first equal to max in the order MAIN(0), LONG_INS(2), LONG_DEL(4), INS(1), DEL(3)
  boundary (Helper::InitCol/InitRow): H(i,0) = max(o + i*e, lo + i*le) (accumulated in type_t), other layers NINF;
           the corner score vector is all 0 (align.cpp).
  Every assignment to type_t wraps: ap_fixed<16,12> (NINF -1024) or <16,16> under -DLONG_TILE (NINF -30000).
Traceback (Traceback::TracebackFixedSize + StateInit/StateMapping):
  StateInit(tbp at the end cell): tbp[1:0]==0 -> MM (covers MAIN and LONG_DEL=0b100), ==1 -> INS, ==3 -> DEL,
  else tbp == 0b0000010 exactly -> LONG_INS, else (LONG_INS with any flag set) the state is left UNINITIALISED
  (undefined behaviour in the stock kernel). Under le >= e and o+e > lo+le, LONG_INS implies the I'-extend flag, so
  every end cell with dir LONG_INS hits the UB. dphls_tp initialises the state to MM (--ub-state mm); the stock
  comparison excludes such pairs (reported as `ub`).
  StateMapping: MM: MAIN -> AL_MMI (diag); else AL_NULL and switch to the layer. INS/LINS: AL_INS, back to MM
  unless the layer's extend flag (bit3 / bit4) is set; DEL/LDEL: AL_DEL, flag bit5 / bit6. Stops after emitting a
  step at row 0 or column 0, then AL_END. Stream codes: 1 INS, 2 MMI, 3 DEL, 4 NULL, 0 END.

CLI:
  tp_ref.py gen --kind mix|full|edge|affedge|tpedge|tpadv --n N --maxlen L --seed S [--pen m,x,o,e,lo,le] -o pairs.txt
  tp_ref.py check pairs.txt kernel.txt --maxlen L --pen m,x,o,e,lo,le --int-bits 12|16 [--ub-state skip|mm]
  tp_ref.py same a.txt b.txt
  tp_ref.py r39tab out.h        # emit the C++ r39 state tables
"""
import argparse
import itertools
import os
import random
import sys
from multiprocessing import Pool

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import affine_ref  # noqa: E402  (pair generators)
import nw_ref  # noqa: E402

try:
    from numba import njit
except ImportError:
    def njit(*a, **k):
        if a and callable(a[0]):
            return a[0]
        return lambda f: f

MM, INS, DEL, LINS, LDEL = 0, 1, 2, 3, 4
LAYER_OF_STATE = {MM: 1, INS: 0, DEL: 2, LINS: 3, LDEL: 4}


@njit(cache=True)
def _wrap(v, ib):
    span = 1 << ib
    half = 1 << (ib - 1)
    return ((v + half) % span) - half


@njit(cache=True)
def fill(q, r, match, mismatch, o, e, lo, le, ninf, ib):
    Q, R = q.shape[0], r.shape[0]
    S = np.zeros((5, Q + 1, R + 1), np.int64)
    P = np.zeros((Q + 1, R + 1), np.int64)
    g = o
    lg = lo
    for j in range(1, R + 1):
        g = _wrap(g + e, ib)
        lg = _wrap(lg + le, ib)
        for k in range(5):
            S[k, 0, j] = ninf
        S[1, 0, j] = g if g > lg else lg
    g = o
    lg = lo
    for i in range(1, Q + 1):
        g = _wrap(g + e, ib)
        lg = _wrap(lg + le, ib)
        for k in range(5):
            S[k, i, 0] = ninf
        S[1, i, 0] = g if g > lg else lg
    for i in range(1, Q + 1):
        for j in range(1, R + 1):
            t = 0
            io = _wrap(S[1, i, j - 1] + o + e, ib)
            ie = _wrap(S[0, i, j - 1] + e, ib)
            lio = _wrap(S[1, i, j - 1] + lo + le, ib)
            lie = _wrap(S[3, i, j - 1] + le, ib)
            do = _wrap(S[1, i - 1, j] + o + e, ib)
            de = _wrap(S[2, i - 1, j] + e, ib)
            ldo = _wrap(S[1, i - 1, j] + lo + le, ib)
            lde = _wrap(S[4, i - 1, j] + le, ib)
            if io < ie:
                iv = ie
                t |= 8
            else:
                iv = io
            if do < de:
                dv = de
                t |= 32
            else:
                dv = do
            if lio < lie:
                liv = lie
                t |= 16
            else:
                liv = lio
            if ldo < lde:
                ldv = lde
                t |= 64
            else:
                ldv = ldo
            m = _wrap(S[1, i - 1, j - 1] + (match if q[i - 1] == r[j - 1] else mismatch), ib)
            mx = m
            mx = mx if mx > iv else iv
            mx = mx if mx > dv else dv
            mx = mx if mx > liv else liv
            mx = mx if mx > ldv else ldv
            if mx == m:
                d = 0
            elif mx == liv:
                d = 2
            elif mx == ldv:
                d = 4
            elif mx == iv:
                d = 1
            else:
                d = 3
            S[0, i, j] = iv
            S[1, i, j] = mx
            S[2, i, j] = dv
            S[3, i, j] = liv
            S[4, i, j] = ldv
            P[i, j] = t | d
    return S, P


@njit(cache=True)
def traceback(P, Q, R, cap, ub_mm):
    """Returns (stream, n, ub). P is (Q+1)x(R+1), 1-indexed cells."""
    out = np.zeros(cap + 8, np.int64)
    n = 0
    r, c = Q - 1, R - 1
    p0 = P[r + 1, c + 1]
    lo2 = p0 & 3
    ub = False
    if lo2 == 0:
        st = MM
    elif lo2 == 1:
        st = INS
    elif lo2 == 3:
        st = DEL
    elif p0 == 2:
        st = LINS
    else:
        ub = True
        st = MM  # dphls_tp convention (state initialised to MM)
    while True:
        p = P[r + 1, c + 1]
        if st == MM:
            d = p & 7
            if d == 0:
                nav = 2
            elif d == 4:
                st = LDEL
                nav = 4
            elif d == 2:
                st = LINS
                nav = 4
            elif d == 3:
                st = DEL
                nav = 4
            elif d == 1:
                st = INS
                nav = 4
            else:
                nav = 2  # unreachable (dir 5..7 never produced); kernel would keep the previous navigation
        elif st == LINS:
            nav = 1
            if (p >> 4) & 1 == 0:
                st = MM
        elif st == LDEL:
            nav = 3
            if (p >> 6) & 1 == 0:
                st = MM
        elif st == DEL:
            nav = 3
            if (p >> 5) & 1 == 0:
                st = MM
        else:
            nav = 1
            if (p >> 3) & 1 == 0:
                st = MM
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
    return out, n, ub


def _enc(s):
    return np.frombuffer(s.encode(), np.uint8).copy()


def check_path(stream, S, q, r, sc, ib):
    """Tie-independent optimality of a kernel stream (without the final 0): replay it on the 5-layer DP values.
    Each step out of layer X at cell c requires X(c) == pred + step cost; open vs extend is decided by the next
    symbol (same symbol and same layer continues = extend). Long vs short layer is not observable from the stream,
    so a gap run is accepted if it is consistent with either layer (I or I' / D or D')."""
    match, mismatch, o, e, lo, le = sc
    w = lambda v: ((v + (1 << (ib - 1))) % (1 << ib)) - (1 << (ib - 1))
    i, j = len(q), len(r)
    H = S[1]
    k = 0
    n = len(stream)
    # The path is a sequence of: MMI steps (from H), or gap runs [optional NULL] + run of 1s or 3s.
    while k < n:
        nav = int(stream[k])
        if nav == 2:
            if H[i, j] != w(H[i - 1, j - 1] + (match if q[i - 1] == r[j - 1] else mismatch)):
                return False
            i, j = i - 1, j - 1
            k += 1
        elif nav == 4 or nav in (1, 3):
            if nav == 4:
                k += 1
                if k >= n:  # NULL as the very last step (stop cell) - accept if H is a gap layer
                    return any(H[i, j] == S[x, i, j] for x in (0, 2, 3, 4))
                nav = int(stream[k])
                if nav not in (1, 3):
                    return False
            # run length
            k0 = k
            while k < n and int(stream[k]) == nav:
                k += 1
            run = k - k0
            truncated = (k >= n)  # run hits the stop cell
            lays = (0, 3) if nav == 1 else (2, 4)
            ok_any = False
            for x in lays:
                oo, ee = (o, e) if x in (0, 2) else (lo, le)
                if H[i, j] != S[x, i, j]:
                    continue
                ci, cj = i, j
                good = True
                for t in range(run):
                    pi, pj = (ci, cj - 1) if nav == 1 else (ci - 1, cj)
                    last = (t == run - 1)
                    if last:
                        if truncated:
                            good = good and (S[x, ci, cj] == w(S[x, pi, pj] + ee) or S[x, ci, cj] == w(H[pi, pj] + oo + ee))
                        else:
                            good = good and S[x, ci, cj] == w(H[pi, pj] + oo + ee)
                    else:
                        good = good and S[x, ci, cj] == w(S[x, pi, pj] + ee)
                    ci, cj = pi, pj
                if good:
                    ok_any = True
                    break
            if not ok_any:
                return False
            if nav == 1:
                j -= run
            else:
                i -= run
        else:
            return False
        if (i <= 0 or j <= 0) and k < n:
            # the kernel stops after emitting at row/col 0 of the 0-indexed grid, i.e. 1-indexed i==1 or j==1
            pass
    return True


def _one(args):
    idx, q, r, sc, ib, ninf, cap, kline, ub_mode = args
    S, P = fill(_enc(q), _enc(r), sc[0], sc[1], sc[2], sc[3], sc[4], sc[5], ninf, ib)
    out, n, ub = traceback(P, len(q), len(r), cap, True)
    overflow = n + 1 > cap
    exp = "".join(str(int(x)) for x in out[:n]) + "0"
    codes = np.unique(P[1:, 1:])
    res = dict(id=idx, score=int(S[1, len(q), len(r)]), overflow=overflow, exp=exp, ub=bool(ub),
               codes=set(int(x) for x in codes))
    if kline is not None:
        t = kline.split()
        ktbi, ktbj, kfull, kst = int(t[2]), int(t[3]), int(t[4]), t[5]
        res["exact"] = (not overflow) and kfull == 0 and (ktbi, ktbj, kst) == (len(q) - 1, len(r) - 1, exp)
        res["optimal"] = (not overflow) and kfull == 0 and kst.endswith("0") and \
            check_path(kst[:-1], S, q, r, sc, ib)
    return res


def theoretical_states():
    S = []
    for d in range(5):
        for ie, lie, de, lde in itertools.product((0, 1), repeat=4):
            if (ie and not lie) or (de and not lde):
                continue
            if d == 2 and not lie:
                continue
            if d == 4 and not lde:
                continue
            S.append(d | ie << 3 | lie << 4 | de << 5 | lde << 6)
    return sorted(S)


STATES39 = theoretical_states()


def check(pairs_path, kernel_path, maxlen, sc, ib, ninf, ub_mode, jobs=None, max_report=8):
    pairs = nw_ref.read_pairs(pairs_path)
    klines = {}
    with open(kernel_path) as f:
        for l in f:
            if l.strip():
                klines[int(l.split()[0])] = l
    cap = 2 * maxlen
    work = [(i, q, r, sc, ib, ninf, cap, klines.get(i), ub_mode) for i, (q, r) in enumerate(pairs)]
    with Pool(jobs or min(len(os.sched_getaffinity(0)), 16)) as p:
        res = p.map(_one, work, chunksize=4)
    ov = [x for x in res if x["overflow"]]
    ubs = [x for x in res if x["ub"] and not x["overflow"]]
    skip_ub = ub_mode == "skip"
    comp = [x for x in res if not x["overflow"] and not (skip_ub and x["ub"])]
    missing = [x["id"] for x in comp if "exact" not in x]
    nexact = sum(1 for x in comp if x.get("exact"))
    nopt = sum(1 for x in comp if x.get("optimal"))
    bad = [x for x in comp if not x.get("exact") or not x.get("optimal")]
    allc = set()
    for x in res:
        allc |= x["codes"]
    outside = sorted(allc - set(STATES39))
    ub_exact = sum(1 for x in ubs if x.get("exact"))
    print(f"pairs={len(res)} compared={len(comp)} overflow_excluded={len(ov)} ub_endcell={len(ubs)}"
          f"{' (excluded; kernel==mm-convention on %d)' % ub_exact if skip_ub else ''} missing={len(missing)} "
          f"exact_match={nexact} optimal_path={nopt} mismatches={len(bad)} "
          f"score_range=[{min(x['score'] for x in res)},{max(x['score'] for x in res)}] "
          f"states_seen={len(allc)} outside39={outside[:12]}{'...' if len(outside) > 12 else ''}")
    for x in bad[:max_report]:
        print(f"  MISMATCH id={x['id']} exact={x.get('exact')} optimal={x.get('optimal')} ub={x['ub']}\n"
              f"    ref   : {x['exp'][:300]}\n    kernel: {klines.get(x['id'], '').strip()[:300]}")
    return len(bad) + len(missing)


def same(a, b):
    la = [l.rstrip("\n") for l in open(a) if l.strip()]
    lb = [l.rstrip("\n") for l in open(b) if l.strip()]
    nb = sum(1 for x, y in zip(la, lb) if x != y) + abs(len(la) - len(lb))
    print(f"lines={len(la)}/{len(lb)} differing={nb}")
    return nb


def tp_edges(m, rng):
    """Edge cases for the two-piece FSM: gaps around the short/long crossover (~20 bp for map-ont/asm5), long gaps
    at either end (end-cell dir LONG_INS / LONG_DEL), two gaps, homopolymers, identical, very unequal lengths."""
    E = []
    base = "".join(rng.choice("ACGT") for _ in range(m))
    for k in (1, 3, 15, 19, 20, 21, 22, 25, 40, 64, m // 4, m // 2, m - 1):
        if not 1 <= k < m:
            continue
        cut = rng.randint(0, m - k)
        E.append((base[:cut] + base[cut + k:], base))        # deletion block
        E.append((base, base[:cut] + base[cut + k:]))        # insertion block
        E.append((base[k:], base))                            # leading gap (query shorter)
        E.append((base, base[:m - k]))                        # trailing gap (ref shorter)
        E.append((base[:m - k], base))                        # trailing long insertion -> end cell dir LONG_INS
        E.append((base, base[k:]))
    E.append((base, base))
    E.append((base[: m // 3] + base[m // 2:], base[: m // 4] + base[m // 2 + 30:]))
    E.append(("A" * m, "A" * max(1, m // 3)))
    E.append(("A" * max(1, m // 3), "A" * m))
    E.append(("ACGT" * (m // 4), "ACGTACGT" * max(1, m // 16)))
    E.append((base[:1], base))
    E.append((base, base[:1]))
    E.append(("".join(rng.choice("ACGT") for _ in range(m)), "".join(rng.choice("ACGT") for _ in range(m))))
    return [(q, r) for q, r in E if 1 <= len(q) <= m and 1 <= len(r) <= m]


def tp_adversarial(m, rng):
    """Tie-heavy / gap-chain-heavy pairs: low-complexity, alternating long gaps, all-mismatch, single bases."""
    out = []
    a = "".join(rng.choice("AC") for _ in range(m))
    out.append((a, "".join(rng.choice("GT") for _ in range(m))))           # all mismatch
    out.append(("AC" * (m // 2), "CA" * (m // 2)))                           # shifted by one everywhere
    out.append(("A" * m, "C" * m))
    out.append(("A" * m, "C" * (m // 2)))
    s = "".join(rng.choice("ACGT") for _ in range(m))
    t = s
    for _ in range(3):                                                        # several long gaps both ways
        k = rng.randint(21, max(22, m // 8))
        c = rng.randint(0, max(0, len(t) - k))
        t = t[:c] + t[c + k:]
    out.append((s, t))
    out.append((t, s))
    out.append(("".join(rng.choice("AAAC") for _ in range(m)), "".join(rng.choice("AAAC") for _ in range(m * 3 // 4))))
    out.append(("ACGTTGCA" * (m // 8), "ACGT" * (m // 8)))
    return [(q, r) for q, r in out if 1 <= len(q) <= m and 1 <= len(r) <= m]


def generate(kind, n, maxlen, seed):
    rng = random.Random(seed)
    if kind in ("tpedge", "tpadv"):
        f = tp_edges if kind == "tpedge" else tp_adversarial
        out = []
        while len(out) < n:
            out.extend(f(maxlen, rng))
        return out[:n]
    return affine_ref.generate(kind, n, maxlen, seed)


def r39tab(path):
    """C++ tables: TP_R39_IDX[128] (7-bit code -> state index, 0 for codes outside the set) and TP_R39_STATE[39]."""
    idx = [0] * 128
    for k, s in enumerate(STATES39):
        idx[s] = k
    with open(path, "w") as f:
        f.write("// generated by tools/tp_ref.py r39tab: the 39 reachable two-piece pointer codes (notes/twopiece)\n")
        f.write("#ifndef TP_R39_TABLES_H\n#define TP_R39_TABLES_H\n#include <ap_int.h>\n")
        f.write("static const ap_uint<6> TP_R39_IDX[128] = {%s};\n" % ", ".join(map(str, idx)))
        f.write("static const ap_uint<7> TP_R39_STATE[39] = {%s};\n" % ", ".join(map(str, STATES39)))
        f.write("#endif\n")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd")
    g = sub.add_parser("gen")
    g.add_argument("--kind", default="mix", choices=["mix", "full", "pbsim", "edge", "affedge", "tpedge", "tpadv"])
    g.add_argument("--n", type=int, default=1000)
    g.add_argument("--maxlen", type=int, default=256)
    g.add_argument("--seed", type=int, default=1)
    g.add_argument("-o", required=True)
    c = sub.add_parser("check")
    c.add_argument("pairs")
    c.add_argument("kernel")
    c.add_argument("--maxlen", type=int, required=True)
    c.add_argument("--pen", default="2,-4,-4,-2,-24,-1")
    c.add_argument("--int-bits", type=int, default=12)
    c.add_argument("--ninf", type=int, default=None)
    c.add_argument("--ub-state", default="mm", choices=["mm", "skip"])
    s = sub.add_parser("same")
    s.add_argument("a")
    s.add_argument("b")
    t = sub.add_parser("r39tab")
    t.add_argument("out")
    a = ap.parse_args()
    if a.cmd == "gen":
        nw_ref.write_pairs(generate(a.kind, a.n, a.maxlen, a.seed), a.o)
    elif a.cmd == "check":
        ninf = a.ninf if a.ninf is not None else (-30000 if a.int_bits >= 16 else -1024)
        sc = tuple(int(x) for x in a.pen.split(","))
        sys.exit(1 if check(a.pairs, a.kernel, a.maxlen, sc, a.int_bits, ninf, a.ub_state) else 0)
    elif a.cmd == "same":
        sys.exit(1 if same(a.a, a.b) else 0)
    elif a.cmd == "r39tab":
        r39tab(a.out)
    else:
        ap.print_help()


if __name__ == "__main__":
    main()

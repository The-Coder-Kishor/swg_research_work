#!/usr/bin/env python3
"""Feasibility model for the score-only fill + certified banded traceback redesign (designs/PLAN_1p5T.md step 4).

Hardware split being modelled:
  1. Fill (score only): the full Lq x Lr matrix, no pointers; outputs S* and the max cell (bi, bj) with the oracle's
     tie rule. That is exactly what tools/swg_ref.py computes before its traceback, so the model reuses that part.
  2. Band engine: recomputes only the cells with |(j - i) - (bj - bi)| <= W, i <= bi, j <= bj, twice:
       L = lower bound, U = upper bound of the true H / I / D. Cells outside the band (but inside the matrix) are not
       known, so they get provable bounds:
         H in [0, min(S*, match * min(i+1, j+1))]              (H >= 0 after the clamp; S* is the global max;
                                                                 a local score gains at most `match` per cell)
         I in [open+ext, min(S*, match * min(i+1, j)) + open+ext] (I >= Iopen = H(i, j-1) + open + ext >= open+ext;
                                                                 every I chain starts from an open off some H)
         D in [open+ext, min(S*, match * min(i, j+1)) + open+ext]
       Matrix borders (row -1 / column -1) are exact. The recurrences are monotone (max, +), so L <= true <= U for
       every band cell.
  3. Certified traceback: walk the oracle's traceback (same StateInit / StateMapping / stop rule). Every decision
     (H source at MM-state cells, the I / D extend bits) must be identical for all values in [L, U]; then it is the
     oracle's decision. Any undecidable step -> FALLBACK (the pair goes to a full-pointer engine or the host).
     A certified path is therefore exact by construction; the model also asserts it equals the oracle's stream.

Reports, per dataset and band half-width W: certified fraction, band cells per pair vs full matrix cells.
  python3 tools/band_tb_model.py <pairs.txt> <oracle.txt> --w 8 16 32 [--n 2000] [--jobs 16]
"""
import argparse, os, sys
import numpy as np
from numba import njit

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import swg_ref  # noqa: E402  (the oracle; untouched)

MATCH, MISM, OPN, EXT = 2, -3, -2, -1
STEP = EXT


@njit(cache=True)
def fill_score(q, r, pe, match, mism, opn, ext, step, ninf):
    """Score-only fill = swg_ref.swg_core minus pointers / traceback. Returns S*, bi, bj and the column maxima of H
    (the hardware's column-carry max already produces them)."""
    Q, R = q.shape[0], r.shape[0]
    H = np.zeros((Q + 1, R + 1), np.int64); I = np.zeros((Q + 1, R + 1), np.int64); D = np.zeros((Q + 1, R + 1), np.int64)
    for j in range(R + 1):
        D[0, j] = ninf
    for i in range(1, Q + 1):
        I[i, 0] = ninf
    best = -(1 << 40); bi = 0; bj = 0
    cmax = np.zeros(R, np.int64)
    for i in range(Q):
        for j in range(R):
            io = H[i + 1, j] + opn + ext; ie = I[i + 1, j] + step
            do = H[i, j + 1] + opn + ext; de = D[i, j + 1] + step
            iv = io if io > ie else ie
            dv = do if do > de else de
            m = H[i, j] + (match if q[i] == r[j] else mism)
            mx = iv if iv > dv else dv
            mx = mx if mx > m else m
            mx = mx if mx >= 0 else 0
            I[i + 1, j + 1] = iv; D[i + 1, j + 1] = dv; H[i + 1, j + 1] = mx
            if mx > cmax[j]:
                cmax[j] = mx
            if mx > best:
                best = mx; bi = i; bj = j
            elif mx == best:
                if (i % pe < bi % pe) or (i % pe == bi % pe and (i // pe < bi // pe or (i // pe == bi // pe and j < bj))):
                    bi = i; bj = j
    return best, bi, bj, cmax


@njit(cache=True)
def band_tb(q, r, S, bi, bj, cmax, usec, W, match, mism, opn, ext, step, ninf, out):
    """Returns (status, k, band_cells, i, j). status 1 = certified (out[:k] = stream incl. final 0); fallback:
    0 = max cell not reproduced in the band, -1 H source undecided, -2 / -3 D / I extend bit undecided, at step k, cell (i, j)."""
    Q, R = q.shape[0], r.shape[0]
    oe = opn + ext
    # arrays with border row/col 0 = row -1 / column -1 (exact)
    HL = np.zeros((Q + 1, R + 1), np.int64); HU = np.zeros((Q + 1, R + 1), np.int64)
    IL = np.zeros((Q + 1, R + 1), np.int64); IU = np.zeros((Q + 1, R + 1), np.int64)
    DL = np.zeros((Q + 1, R + 1), np.int64); DU = np.zeros((Q + 1, R + 1), np.int64)
    for j in range(R + 1):
        DL[0, j] = ninf; DU[0, j] = ninf
    for i in range(1, Q + 1):
        IL[i, 0] = ninf; IU[i, 0] = ninf
    dc = bj - bi
    cells = 0
    # column bound on H: cb[j] = cmax[j] (usec) else S;  row-prefix bound on I: ib[j] = max_{j' < j} cb[j'] - (j - j' - 1)
    cb = np.empty(R, np.int64); ib = np.empty(R + 1, np.int64)
    for j in range(R):
        cb[j] = cmax[j] if usec else S
    run = -(1 << 30)
    for j in range(R + 1):
        ib[j] = run          # bound on H(i, j') for j' < j, decayed by the extension cost to column j
        if j < R:
            run = (run - 1) if (run - 1) > cb[j] else cb[j]
    for i in range(Q):
        for j in range(R):
            a, b = i + 1, j + 1
            inb = (i <= bi) and (j <= bj) and (abs((j - i) - dc) <= W)
            if not inb:   # provable bounds for an unknown cell
                hu = min(match * min(i + 1, j + 1), cb[j])
                iu = min(match * min(i + 1, j), ib[j] if j > 0 else 0) + oe
                du = min(match * min(i, j + 1), cb[j]) + oe
                HL[a, b] = 0; HU[a, b] = hu
                IL[a, b] = oe; IU[a, b] = iu
                DL[a, b] = oe; DU[a, b] = du
                continue
            cells += 1
            s = match if q[i] == r[j] else mism
            for lo in range(2):
                if lo == 1:
                    Hl, Il, Dl, Hu, Iu, Du = HL, IL, DL, HL, IL, DL
                else:
                    Hl, Il, Dl, Hu, Iu, Du = HU, IU, DU, HU, IU, DU
                io = Hl[a, j] + oe; ie = Il[a, j] + step
                do = Hl[i, b] + oe; de = Dl[i, b] + step
                iv = io if io > ie else ie
                dv = do if do > de else de
                m = Hl[i, j] + s
                mx = iv if iv > dv else dv
                mx = mx if mx > m else m
                mx = mx if mx >= 0 else 0
                if lo == 0:   # true H <= column bound, true I / D <= bound + open + extend: clamp the upper bound
                    mx = min(mx, cb[j]); iv = min(iv, (ib[j] if j > 0 else 0) + oe); dv = min(dv, cb[j] + oe)
                Hu[a, b] = mx; Iu[a, b] = iv; Du[a, b] = dv
    if HL[bi + 1, bj + 1] != S:
        return 0, 0, cells, bi, bj
    # certified traceback (same walk as swg_ref.swg_core)
    i, j = bi, bj
    # StateInit from bits[1:0] at the max cell
    d0 = cert_src(HL, HU, IL, IU, DL, DU, q, r, i, j, match, mism)
    if d0 < 0:
        return -1, 0, cells, bi, bj
    state = 0 if d0 == 2 else (2 if d0 == 3 else 1)
    k = 0
    cap = out.shape[0] - 1
    while True:
        if state == 0:
            d = cert_src(HL, HU, IL, IU, DL, DU, q, r, i, j, match, mism)
            if d < 0:
                return -1, k, cells, i, j
            if d == 2:
                nav = 2
            elif d == 3:
                state = 2; nav = 4
            else:
                state = 1; nav = 4
        elif state == 2:
            nav = 3
            # bit 3 = !(Dopen > Dext) at (i, j): Dopen = H(i-1, j) + oe, Dext = D(i-1, j) + step
            lo_o = HL[i, j + 1] + oe; hi_o = HU[i, j + 1] + oe
            lo_e = DL[i, j + 1] + step; hi_e = DU[i, j + 1] + step
            if lo_o > hi_e:
                state = 0            # open wins for sure: bit 3 = 0 -> MM
            elif not (hi_o <= lo_e):
                return -2, k, cells, i, j   # undecided
        else:
            nav = 1
            lo_o = HL[i + 1, j] + oe; hi_o = HU[i + 1, j] + oe
            lo_e = IL[i + 1, j] + step; hi_e = IU[i + 1, j] + step
            if lo_o > hi_e:
                state = 0
            elif not (hi_o <= lo_e):
                return -3, k, cells, i, j
        if k < cap:
            out[k] = nav
        k += 1
        if i <= 0 or j <= 0:
            break
        if nav == 1:
            j -= 1
        elif nav == 3:
            i -= 1
        elif nav == 2:
            i -= 1; j -= 1
    if k < cap:
        out[k] = 0
    k += 1
    return 1, k, cells, i, j


@njit(cache=True)
def cert_src(HL, HU, IL, IU, DL, DU, q, r, i, j, match, mism):
    """H source at cell (i, j) (1 LEFT / 3 UP / 2 DIAG) if the same for every value in [L, U], else -1.
    Oracle: M = max(iv, dv, m, 0); LEFT iff iv == M; else UP iff dv == M; else DIAG."""
    a, b = i + 1, j + 1
    s = match if q[i] == r[j] else mism
    ivl, ivu = IL[a, b], IU[a, b]
    dvl, dvu = DL[a, b], DU[a, b]
    ml, mu = HL[i, j] + s, HU[i, j] + s
    # LEFT certain: iv >= max(dv, m, 0) for all values
    if ivl >= max(dvu, mu, 0):
        return 1
    left_imp = ivu < max(dvl, ml, 0)   # iv < M for all values
    if not left_imp:
        return -1
    if dvl >= max(mu, 0):             # dv == M (iv < M already certain)
        return 3
    up_imp = dvu < max(ivl, ml, 0)
    if up_imp:
        return 2
    return -1


ENC = swg_ref.ENC


def work(args):
    pairs, refs, Ws, ninf, usec = args
    res = []
    out = np.zeros(1100, np.int8)
    for (q, r), ref in zip(pairs, refs):
        qa = np.array([ENC[c] for c in q], np.int8); ra = np.array([ENC[c] for c in r], np.int8)
        S, bi, bj, cmax = fill_score(qa, ra, 256, MATCH, MISM, OPN, EXT, STEP, ninf)
        row = [len(q) * len(r)]
        for W in Ws:
            st, k, cells, fi, fj = band_tb(qa, ra, S, bi, bj, cmax, usec, W, MATCH, MISM, OPN, EXT, STEP, ninf, out)
            if st == 1:
                stream = "".join(str(int(v)) for v in out[:k])
                got = f"{S} {bi} {bj} 0 {stream}"
                if got != ref:
                    raise SystemExit(f"CERTIFIED BUT WRONG: {q} {r} W={W}\n got {got}\n ref {ref}")
            plen = len(ref.split()[-1])
            row.append((st, cells, k / max(1, plen), S))
        res.append(row)
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("pairs"); ap.add_argument("oracle")
    ap.add_argument("--w", type=int, nargs="+", default=[8, 16, 32])
    ap.add_argument("--n", type=int, default=0)
    ap.add_argument("--jobs", type=int, default=min(len(os.sched_getaffinity(0)), 32))
    ap.add_argument("--ninf", type=int, default=-1024)
    ap.add_argument("--colmax", action="store_true", help="bound unknown cells by the fill's column maxima (else by S*)")
    a = ap.parse_args()
    pairs = [tuple(l.split()) if len(l.split()) == 2 else None for l in open(a.pairs)]
    refs = [" ".join(l.split()[1:]) for l in open(a.oracle)]
    keep = [(p, rf) for p, rf in zip(pairs, refs) if p is not None]
    if a.n:
        keep = keep[:a.n]
    P = [k[0] for k in keep]; Rf = [k[1] for k in keep]
    import multiprocessing as mp
    per = max(1, -(-len(P) // (a.jobs * 4)))
    tasks = [(P[i:i + per], Rf[i:i + per], a.w, a.ninf, a.colmax) for i in range(0, len(P), per)]
    fill_score(np.zeros(1, np.int8), np.zeros(1, np.int8), 256, MATCH, MISM, OPN, EXT, STEP, a.ninf)
    band_tb(np.zeros(1, np.int8), np.zeros(1, np.int8), 0, 0, 0, np.zeros(1, np.int64), False, 1, MATCH, MISM, OPN, EXT, STEP, a.ninf, np.zeros(8, np.int8))
    rows = []
    with mp.Pool(a.jobs) as pool:
        for part in pool.imap(work, tasks):
            rows.extend(part)
    full = sum(r[0] for r in rows)
    print(f"{os.path.basename(os.path.dirname(a.pairs))}: {len(rows)} pairs, {full / len(rows):.0f} full cells/pair")
    for x, W in enumerate(a.w):
        ok = sum(1 for r in rows if r[1 + x][0] == 1)
        bc = sum(r[1 + x][1] for r in rows)
        print(f"  W={W:3d} (band {2 * W + 1:3d} diagonals): certified {ok}/{len(rows)} = {100 * ok / len(rows):6.2f} %  "
              f"band cells {100 * bc / full:5.1f} % of the full matrix (x2 for L and U)")
        fails = [r[1 + x] for r in rows if r[1 + x][0] != 1]
        if fails:
            from collections import Counter
            c = Counter(f[0] for f in fails)
            pos = sorted(f[2] for f in fails)
            print(f"      fallbacks by cause {dict(c)} (0 max not in band, -1 H source, -2 D bit, -3 I bit); "
                  f"failing step / path length: median {pos[len(pos) // 2]:.2f}, "
                  f"<0.1: {sum(p < 0.1 for p in pos)}, >0.5: {sum(p > 0.5 for p in pos)}")
    print("ALL_CERTIFIED_EXACT (every certified stream equals the oracle)")


if __name__ == "__main__":
    main()

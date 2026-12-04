#!/usr/bin/env python3
"""Reference for DP-HLS *banded* (BANDING FIXED) global two-piece affine (notes/banded_tp/RESULTS.md).

Two independent models of third_party/DP-HLS src/align.cpp Align::Fixed::{AlignStatic,ChunkCompute} with the
two-piece PE of kernels/banding_global_two_piece_affine (same PE, tie rules and FSM as tools/tp_ref.py):

  literal : a cycle-level emulation of the systolic loop -- chunks of PE rows, wavefront i from chunk_start_col to
            chunk_end_col + lql - 1, the entering/exiting one-PE-per-wavefront NINF forcing, l_lim/u_lim registers that
            persist across chunks, PrepareScoreBuffer (absolute wavefront index i < PE injects init_col), the
            init_row_scr row buffer (rewritten only where predicate[PE-1]), every PE computing every wavefront
            (out-of-band PEs compute garbage), TB words written at p_cols (bin: unconditional, perpe: predicated),
            InitializeMaxScores' banded start address, and TracebackFixedSize<2*BW-1> walking the physical TB memory.
            Uninitialised registers are *tainted*; any in-band cell that reads a tainted value is reported (band_leak),
            and any traceback step that reads a word/PE written with predicate false (or never written) is reported
            (tb_oob). Both must be 0 for the band semantics below to be the kernel's.
  clean   : textbook banded DP on cells (r, j), 0-based, in band iff r-BW <= j <= r+BW-1 (2*BW cells per row,
            clipped to [0,R)), out-of-band neighbours = all-NINF vector, border row H(-1,j) usable as an up neighbour
            only for j <= BW-2 (the up of (0, BW-1) is NINF, as is every upper-edge cell's up), border column usable for
            rows r <= BW (the kernel's l_lim <= 0 rule), corner = 0. Same FSM traceback on 1-indexed cells.
  `literal` is the oracle the kernel is compared with; `clean` == `literal` on every in-band cell is checked on every
  pair (cross_mismatch), so a pass also says the kernel computes exactly the textbook band.

Admissible pair: the global end cell is inside the band, Q - BW <= R <= Q + BW - 1. Outside it the kernel reads a TB
address that was never written for this alignment (stale memory). The testbench/host refuse such pairs and print
"<id> 9 -1 -1 1 X"; `check` expects that sentinel.

CLI:
  tp_band_ref.py gen --kind mix|full|pbsim|tpedge|tpadv|bandedge|bandrand --n N --maxlen L --bw BW --seed S -o pairs.txt
  tp_band_ref.py check pairs.txt kernel.txt --maxlen L --pe PE --bw BW --pen m,x,o,e,lo,le --int-bits 12|16|20
           [--ninf V] [--ub-state skip|mm] [--scheme bin|perpe] [--no-optimal]
  tp_band_ref.py selftest   # banded with BW >= L equals tools/tp_ref.py (unbanded), literal == clean, etc.
"""
import argparse
import os
import random
import sys
from multiprocessing import Pool

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tp_ref  # noqa: E402
import nw_ref  # noqa: E402

try:
    from numba import njit
except ImportError:  # pragma: no cover
    def njit(*a, **k):
        if a and callable(a[0]):
            return a[0]
        return lambda f: f


@njit(cache=True)
def _w(v, ib):
    span = 1 << ib
    half = 1 << (ib - 1)
    return ((v + half) % span) - half


@njit(cache=True)
def _pe(qc, rc, up, dg, lf, match, mismatch, o, e, lo, le, ib, out):
    """GlobalTwoPieceAffine::PE::Compute. layers 0 I, 1 H, 2 D, 3 I', 4 D'. Returns tbp."""
    io = _w(lf[1] + o + e, ib)
    ie = _w(lf[0] + e, ib)
    lio = _w(lf[1] + lo + le, ib)
    lie = _w(lf[3] + le, ib)
    do = _w(up[1] + o + e, ib)
    de = _w(up[2] + e, ib)
    ldo = _w(up[1] + lo + le, ib)
    lde = _w(up[4] + le, ib)
    t = 0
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
    m = _w(dg[1] + (match if qc == rc else mismatch), ib)
    mx = m
    d = 0
    if mx < liv:
        mx = liv
        d = 2
    if mx < ldv:
        mx = ldv
        d = 4
    if mx < iv:
        mx = iv
        d = 1
    if mx < dv:
        mx = dv
        d = 3
    out[0] = iv
    out[1] = mx
    out[2] = dv
    out[3] = liv
    out[4] = ldv
    return t | d


@njit(cache=True)
def _border(maxlen, o, e, lo, le, ninf, ib):
    """Helper::InitCol / InitRow: element k = [NINF, max(o+(k+1)e, lo+(k+1)le), NINF, NINF, NINF] (accumulated)."""
    b = np.empty((maxlen, 5), np.int64)
    g = o
    lg = lo
    for k in range(maxlen):
        g = _w(g + e, ib)
        lg = _w(lg + le, ib)
        for x in range(5):
            b[k, x] = ninf
        b[k, 1] = g if g > lg else lg
    return b


@njit(cache=True)
def literal(q, r, PE, BW, MAXQ, MAXR, match, mismatch, o, e, lo, le, ninf, ib, perpe):
    """Returns (mem[depth, PE] pointers, wr[depth, PE] (1 = written with predicate true for this alignment,
    2 = written with predicate false (bin only), 0 = never written), band_leak, Hrec (Q, 2BW) in-band H (layer 1),
    Prec (Q, 2BW) in-band pointers, start (ck, pe, p_col, tb_i, tb_j))."""
    Q = q.shape[0]
    R = r.shape[0]
    CK = MAXQ // PE
    TBCW = 2 * BW + PE - 1 + PE - 1
    mem = np.zeros((CK * TBCW, PE), np.int64)
    wr = np.zeros((CK * TBCW, PE), np.int8)
    Hrec = np.full((Q, 2 * BW), -(1 << 40), np.int64)
    Prec = np.full((Q, 2 * BW), -1, np.int64)
    qbuf = np.zeros(MAXQ, np.int64)
    rbuf = np.zeros(MAXR, np.int64)
    qbuf[:Q] = q
    rbuf[:R] = r
    init_col = _border(MAXQ, o, e, lo, le, ninf, ib)
    init_row = _border(MAXR, o, e, lo, le, ninf, ib)
    loc_col = np.zeros((PE + 1, 5), np.int64)       # chunk_col_scores_inf_t local_init_col_score; [PE] = 0 vector
    leak = 0
    l_lim = -BW
    u_lim = BW - 1
    p_col_offset = 0
    p_int = BW
    sb = np.zeros((PE + 1, 5), np.int64)
    sbt = np.ones(PE + 1, np.bool_)                   # taint
    dp = np.zeros((PE + 1, 2, 5), np.int64)
    dpt = np.ones((PE + 1, 2), np.bool_)
    lref = np.zeros(PE, np.int64)
    lreft = np.ones(PE, np.bool_)
    out = np.zeros(5, np.int64)
    tb = np.zeros(PE, np.int64)
    pred = np.zeros(PE, np.bool_)
    ck = 0
    i0 = 0
    while i0 < Q:
        lql = PE if PE < Q - i0 else Q - i0
        p_col = p_int + p_col_offset
        p_int = p_int - PE if p_int > PE else 0
        # PrepareLocals
        for x in range(5):
            loc_col[0, x] = loc_col[PE, x]
        for k in range(PE):
            for x in range(5):
                loc_col[k + 1, x] = init_col[i0 + k, x]
        lq = qbuf[i0:i0 + PE].copy()
        colp = np.zeros(PE, np.bool_)
        for k in range(PE):
            colp[k] = k < lql
        # ChunkCompute (score_buff, dp_mem, local_reference are fresh locals: tainted)
        sbt[:] = True
        dpt[:, :] = True
        lreft[:] = True
        start_col = l_lim if l_lim > 0 else 0
        end_col = u_lim + PE - 1 if u_lim + PE - 1 <= R - 1 else R - 1
        ent_pe = 0
        ext_pe = 0
        ent_sh = np.zeros(PE, np.bool_)
        ext_sh = np.ones(PE, np.bool_)
        if l_lim > 0:
            for x in range(5):
                dp[0, 0, x] = init_row[start_col - 1, x]
        else:
            for x in range(5):
                dp[0, 0, x] = loc_col[0, x]
        dpt[0, 0] = False
        pc = p_col
        i = start_col
        while i < end_col + lql:
            lo_cl = l_lim if l_lim > 0 else 0
            entering = ent_pe < PE and lo_cl == i - ent_pe
            up_cl = u_lim if u_lim < R else R
            exiting = ext_pe < PE and up_cl == i - ext_pe
            if entering:
                for k in range(PE - 1, 0, -1):
                    ent_sh[k] = ent_sh[k - 1]
                ent_sh[0] = True
            for k in range(PE):
                pred[k] = colp[k] and ent_sh[k] and ext_sh[k]
            for k in range(PE - 1, 0, -1):
                lref[k] = lref[k - 1]
                lreft[k] = lreft[k - 1]
            lref[0] = rbuf[i] if i < MAXR else 0
            lreft[0] = False
            # PrepareScoreBuffer
            if i < MAXR:
                for x in range(5):
                    sb[0, x] = init_row[i, x]
                sbt[0] = False
            if i < PE:
                for x in range(5):
                    sb[i + 1, x] = loc_col[i + 1, x]
                sbt[i + 1] = False
            if exiting:
                for x in range(5):
                    sb[ext_pe, x] = ninf
                sbt[ext_pe] = False
            if entering:
                if l_lim <= 0:
                    for x in range(5):
                        sb[ent_pe + 1, x] = loc_col[ent_pe + 1, x]
                else:
                    for x in range(5):
                        sb[ent_pe + 1, x] = ninf
                sbt[ent_pe + 1] = False
            # UpdateDPMemSep
            for j in range(PE + 1):
                for x in range(5):
                    dp[j, 1, x] = dp[j, 0, x]
                    dp[j, 0, x] = sb[j, x]
                dpt[j, 1] = dpt[j, 0]
                dpt[j, 0] = sbt[j]
            # PEUnrollFixedSep: PE k: up dp[k][0], diag dp[k][1], left dp[k+1][0] -> sb[k+1]
            for k in range(PE):
                tb[k] = _pe(lq[k], lref[k], dp[k, 0], dp[k, 1], dp[k + 1, 0], match, mismatch, o, e, lo, le, ib, out)
                for x in range(5):
                    sb[k + 1, x] = out[x]
                tainted_in = dpt[k, 0] or dpt[k, 1] or dpt[k + 1, 0] or lreft[k]
                if pred[k]:
                    rr = i0 + k
                    jj = i - k
                    if jj >= R:
                        # u_lim >= R: the PE exits at j = R, so column R (outside the matrix) is predicated once;
                        # nothing reads it (TB starts at R-1 and moves left; init_row[R] is never read as an up).
                        sbt[k + 1] = tainted_in
                        continue
                    if tainted_in:
                        leak += 1
                    c = jj - rr + BW
                    if 0 <= c < 2 * BW and rr < Q:
                        Hrec[rr, c] = out[1]
                        Prec[rr, c] = tb[k]
                    else:
                        leak += 1000000  # predicate true outside the textbook band
                sbt[k + 1] = tainted_in or (not pred[k])
            # ArrangeTBP
            for k in range(PE):
                if pred[k]:
                    mem[pc, k] = tb[k]
                    wr[pc, k] = 1
                elif not perpe:
                    mem[pc, k] = tb[k]
                    wr[pc, k] = 2
            # PreserveRowScore
            if pred[PE - 1]:
                for x in range(5):
                    init_row[i - PE + 1, x] = sb[PE, x]
            pc += 1
            if entering:
                ent_pe += 1
                l_lim += 1
            if exiting:
                for k in range(PE - 1, 0, -1):
                    ext_sh[k] = ext_sh[k - 1]
                ext_sh[0] = False
                ext_pe += 1
                u_lim += 1
            i += 1
        p_col_offset += TBCW
        i0 += PE
        ck += 1
    # InitializeMaxScores (DetermineFixedBandingGlobalTracebackCoordinate) + ReductionMaxScores
    max_pe = (Q - 1) % PE
    max_ck = (Q - 1) // PE
    p_col_s = max_ck * TBCW + max_pe + R - (max_ck * PE - BW) - 1
    tb_i = max_ck * PE + max_pe
    tb_j = p_col_s - max_ck * TBCW - max_pe + (PE * max_ck - BW)
    start = np.array([max_ck, max_pe, p_col_s, tb_i, tb_j], np.int64)
    return mem, wr, leak, Hrec, Prec, start


@njit(cache=True)
def tb_literal(mem, wr, start, PE, BW, cap):
    """TracebackFixedSize<2*BW-1> on the physical memory. Returns (stream, n, ub, oob)."""
    VCW = 2 * BW - 1
    out = np.zeros(cap + 8, np.int64)
    n = 0
    chunk, pe, col, v_row, v_col = start[0], start[1], start[2], start[3], start[4]
    oob = 0
    if col < 0 or col >= mem.shape[0]:
        return out, 0, False, 1
    p0 = mem[col, pe]
    if wr[col, pe] != 1:
        oob += 1
    lo2 = p0 & 3
    ub = False
    if lo2 == 0:
        st = 0
    elif lo2 == 1:
        st = 1
    elif lo2 == 3:
        st = 2
    elif p0 == 2:
        st = 3
    else:
        ub = True
        st = 0
    nav = 2
    while True:
        if col < 0 or col >= mem.shape[0]:
            oob += 1
            break
        p = mem[col, pe]
        if wr[col, pe] != 1:
            oob += 1
        if st == 0:
            d = p & 7
            if d == 0:
                nav = 2
            elif d == 1:
                st = 1
                nav = 4
            elif d == 3:
                st = 2
                nav = 4
            elif d == 4:
                st = 4
                nav = 4
            elif d == 2:
                st = 3
                nav = 4
            # else: navigation unchanged (dir 5..7 never produced)
        elif st == 2:
            nav = 3
            if (p >> 5) & 1 == 0:
                st = 0
        elif st == 1:
            nav = 1
            if (p >> 3) & 1 == 0:
                st = 0
        elif st == 3:
            nav = 1
            if (p >> 4) & 1 == 0:
                st = 0
        else:
            nav = 3
            if (p >> 6) & 1 == 0:
                st = 0
        if n < cap + 8:
            out[n] = nav
        n += 1
        if n > 4 * cap:
            break
        if v_row <= 0 or v_col <= 0:
            break
        if nav == 1:
            col -= 1
            v_col -= 1
        elif nav == 3:
            if pe == 0:
                pe = PE - 1
                col -= VCW
                chunk -= 1
            else:
                col -= 1
                pe -= 1
            v_row -= 1
        elif nav == 2:
            col -= 1
            if pe == 0:
                pe = PE - 1
                col -= VCW
                chunk -= 1
            else:
                col -= 1
                pe -= 1
            v_row -= 1
            v_col -= 1
    return out, n, ub, oob


@njit(cache=True)
def clean(q, r, BW, match, mismatch, o, e, lo, le, ninf, ib):
    """Textbook banded DP (see module doc). Sb[x, i, c] for 1-indexed (i, jj), c = jj - i + BW + 1 in [0, 2BW+2);
    cell (i, jj) (1 <= i <= Q, 1 <= jj <= R) is in band iff jj - i in [-BW, BW-1]. Returns (Sb, Pb)."""
    Q = q.shape[0]
    R = r.shape[0]
    W = 2 * BW + 2
    Sb = np.full((5, Q + 1, W), ninf, np.int64)
    Pb = np.full((Q + 1, W), -1, np.int64)
    # border row i = 0: jj in [0, BW-1] available (jj = 0 corner)
    g = o
    lg = lo
    for jj in range(1, min(R, BW - 1) + 1):
        g = _w(g + e, ib)
        lg = _w(lg + le, ib)
        Sb[1, 0, jj + BW + 1] = g if g > lg else lg
    for x in range(5):
        Sb[x, 0, BW + 1] = 0
    # border col jj = 0: rows i with (i-1) <= BW, i.e. i <= BW + 1 -> c = -i + BW + 1 >= 0
    g = o
    lg = lo
    for i in range(1, min(Q, BW + 1) + 1):
        g = _w(g + e, ib)
        lg = _w(lg + le, ib)
        Sb[1, i, -i + BW + 1] = g if g > lg else lg
    up = np.empty(5, np.int64)
    dg = np.empty(5, np.int64)
    lf = np.empty(5, np.int64)
    out = np.empty(5, np.int64)
    for i in range(1, Q + 1):
        jlo = max(1, i - BW)
        jhi = min(R, i + BW - 1)
        for jj in range(jlo, jhi + 1):
            c = jj - i + BW + 1
            for x in range(5):
                lf[x] = Sb[x, i, c - 1]
                dg[x] = Sb[x, i - 1, c]
                up[x] = Sb[x, i - 1, c + 1] if c + 1 < W else ninf
            Pb[i, c] = _pe(q[i - 1], r[jj - 1], up, dg, lf, match, mismatch, o, e, lo, le, ib, out)
            for x in range(5):
                Sb[x, i, c] = out[x]
    return Sb, Pb


@njit(cache=True)
def tb_clean(Pb, Q, R, BW, cap):
    out = np.zeros(cap + 8, np.int64)
    n = 0
    i, jj = Q, R
    c = jj - i + BW + 1
    if c < 1 or c > 2 * BW:
        return out, 0, False, 1
    p0 = Pb[i, c]  # noqa
    lo2 = p0 & 3
    ub = False
    if lo2 == 0:
        st = 0
    elif lo2 == 1:
        st = 1
    elif lo2 == 3:
        st = 2
    elif p0 == 2:
        st = 3
    else:
        ub = True
        st = 0
    nav = 2
    oob = 0
    edge = 0
    while True:
        c = jj - i + BW + 1
        if c < 1 or c > 2 * BW or Pb[i, c] < 0:
            oob += 1
            break
        if c == 1 or c == 2 * BW:
            edge = 1
        p = Pb[i, c]
        if st == 0:
            d = p & 7
            if d == 0:
                nav = 2
            elif d == 1:
                st = 1
                nav = 4
            elif d == 3:
                st = 2
                nav = 4
            elif d == 4:
                st = 4
                nav = 4
            elif d == 2:
                st = 3
                nav = 4
        elif st == 2:
            nav = 3
            if (p >> 5) & 1 == 0:
                st = 0
        elif st == 1:
            nav = 1
            if (p >> 3) & 1 == 0:
                st = 0
        elif st == 3:
            nav = 1
            if (p >> 4) & 1 == 0:
                st = 0
        else:
            nav = 3
            if (p >> 6) & 1 == 0:
                st = 0
        if n < cap + 8:
            out[n] = nav
        n += 1
        if i - 1 <= 0 or jj - 1 <= 0:
            break
        if nav == 1:
            jj -= 1
        elif nav == 3:
            i -= 1
        elif nav == 2:
            i -= 1
            jj -= 1
    return out, n, ub, oob + 2 * edge


class BandS:
    """Full-matrix-like accessor S[x][i, j] over the banded store (out-of-band -> NINF), for tp_ref-style replay."""

    def __init__(self, Sb, BW, ninf):
        self.Sb, self.BW, self.ninf = Sb, BW, ninf

    def get(self, x, i, j):
        c = j - i + self.BW + 1
        if c < 0 or c >= self.Sb.shape[2]:
            return self.ninf
        return int(self.Sb[x, i, c])


def check_path_banded(stream, BS, q, r, sc, ib):
    """tp_ref.check_path on the banded store: tie-independent optimality of the kernel stream w.r.t. the band."""
    match, mismatch, o, e, lo, le = sc
    w = lambda v: ((v + (1 << (ib - 1))) % (1 << ib)) - (1 << (ib - 1))
    S = lambda x, i, j: BS.get(x, i, j)
    H = lambda i, j: BS.get(1, i, j)
    i, j = len(q), len(r)
    k = 0
    n = len(stream)
    while k < n:
        nav = int(stream[k])
        if nav == 2:
            if H(i, j) != w(H(i - 1, j - 1) + (match if q[i - 1] == r[j - 1] else mismatch)):
                return False
            i, j = i - 1, j - 1
            k += 1
        elif nav in (1, 3, 4):
            if nav == 4:
                k += 1
                if k >= n:
                    return any(H(i, j) == S(x, i, j) for x in (0, 2, 3, 4))
                nav = int(stream[k])
                if nav not in (1, 3):
                    return False
            k0 = k
            while k < n and int(stream[k]) == nav:
                k += 1
            run = k - k0
            truncated = (k >= n)
            lays = (0, 3) if nav == 1 else (2, 4)
            ok_any = False
            for x in lays:
                oo, ee = (o, e) if x in (0, 2) else (lo, le)
                if H(i, j) != S(x, i, j):
                    continue
                ci, cj = i, j
                good = True
                for t in range(run):
                    pi, pj = (ci, cj - 1) if nav == 1 else (ci - 1, cj)
                    if t == run - 1:
                        if truncated:
                            good = good and (S(x, ci, cj) == w(S(x, pi, pj) + ee) or S(x, ci, cj) == w(H(pi, pj) + oo + ee))
                        else:
                            good = good and S(x, ci, cj) == w(H(pi, pj) + oo + ee)
                    else:
                        good = good and S(x, ci, cj) == w(S(x, pi, pj) + ee)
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
    return True


def admissible(Q, R, BW):
    return Q - BW <= R <= Q + BW - 1 and Q >= 1 and R >= 1


def _enc(s):
    return np.frombuffer(s.encode(), np.uint8).copy().astype(np.int64)


def run_pair(q, r, sc, ib, ninf, PE, BW, MAXQ, MAXR, perpe=False, want_clean=True):
    """Returns dict: admissible, exp (stream with final 0), ub, overflow, leak, oob, cross (literal vs clean
    in-band differences), clean_oob, score, codes (set of in-band pointer codes), Sb (if want_clean)."""
    Q, R = len(q), len(r)
    res = dict(admissible=admissible(Q, R, BW))
    if not res["admissible"]:
        return res
    qa, ra = _enc(q), _enc(r)
    cap = MAXQ + MAXR
    mem, wr, leak, Hrec, Prec, start = literal(qa, ra, PE, BW, MAXQ, MAXR, *sc, ninf, ib, perpe)
    out, n, ub, oob = tb_literal(mem, wr, start, PE, BW, cap)
    res.update(leak=int(leak), oob=int(oob), ub=bool(ub), overflow=(n + 1 > cap),
               exp="".join(str(int(x)) for x in out[:n]) + "0", tb_i=int(start[3]), tb_j=int(start[4]))
    m = Prec >= 0
    res["codes"] = set(int(x) for x in np.unique(Prec[m]))
    res["hmin"] = int(Hrec[m].min()) if m.any() else 0   # lowest in-band H (vs tpb_host_check.h's bound)
    if want_clean:
        Sb, Pb = clean(qa, ra, BW, *sc, ninf, ib)
        # compare in-band cells: literal record (r, c = j - r + BW) vs clean (i = r+1, cc = (j+1) - (r+1) + BW + 1)
        Pc = Pb[1:, 1:2 * BW + 1]
        Hc = Sb[1, 1:, 1:2 * BW + 1]
        inband = Pc >= 0
        res["cross"] = int(np.sum(inband != m) + np.sum((Pc != Prec) & inband) + np.sum((Hc != Hrec) & inband))
        cout, cn, cub, coob = tb_clean(Pb, Q, R, BW, cap)
        cexp = "".join(str(int(x)) for x in cout[:cn]) + "0"
        res["clean_oob"] = int(coob & 1)
        res["edge"] = bool(coob & 2)   # the traceback path visits a cell on the band edge (j - r = -BW or BW-1)
        res["cross_tb"] = (cexp != res["exp"]) or (cub != ub)
        res["score"] = int(Sb[1, Q, R - Q + BW + 1])
        res["Sb"] = Sb
    return res


def _one(args):
    idx, q, r, sc, ib, ninf, PE, BW, MAXQ, MAXR, kline, perpe, want_opt = args
    res = run_pair(q, r, sc, ib, ninf, PE, BW, MAXQ, MAXR, perpe=perpe, want_clean=True)
    res["id"] = idx
    Sb = res.pop("Sb", None)
    if kline is None:
        return res
    t = kline.split()
    if not res["admissible"]:
        res["exact"] = (t[1] == "9")
        res["optimal"] = res["exact"]
        return res
    ktbi, ktbj, kfull, kst = int(t[2]), int(t[3]), int(t[4]), t[5]
    good = (not res["overflow"]) and kfull == 0 and t[1] == "0"
    res["exact"] = good and (ktbi, ktbj, kst) == (res["tb_i"], res["tb_j"], res["exp"])
    if want_opt and Sb is not None:
        res["optimal"] = good and kst.endswith("0") and check_path_banded(kst[:-1], BandS(Sb, BW, ninf), q, r, sc, ib)
    else:
        res["optimal"] = res["exact"]
    return res


def check(pairs_path, kernel_path, maxlen, PE, BW, sc, ib, ninf, ub_mode, perpe=False, want_opt=True, jobs=None,
          max_report=8):
    pairs = nw_ref.read_pairs(pairs_path)
    klines = {}
    with open(kernel_path) as f:
        for l in f:
            if l.strip():
                klines[int(l.split()[0])] = l
    work = [(i, q, r, sc, ib, ninf, PE, BW, maxlen, maxlen, klines.get(i), perpe, want_opt)
            for i, (q, r) in enumerate(pairs)]
    with Pool(jobs or min(len(os.sched_getaffinity(0)), 16)) as p:
        res = p.map(_one, work, chunksize=2)
    inadm = [x for x in res if not x["admissible"]]
    adm = [x for x in res if x["admissible"]]
    ov = [x for x in adm if x["overflow"]]
    ubs = [x for x in adm if x["ub"] and not x["overflow"]]
    skip_ub = ub_mode == "skip"
    comp = [x for x in adm if not x["overflow"] and not (skip_ub and x["ub"])]
    missing = [x["id"] for x in res if "exact" not in x]
    nexact = sum(1 for x in comp if x.get("exact"))
    nopt = sum(1 for x in comp if x.get("optimal"))
    bad = [x for x in comp if not x.get("exact") or not x.get("optimal")]
    bad_inadm = [x for x in inadm if not x.get("exact")]
    leak = sum(x["leak"] for x in adm)
    oob = sum(1 for x in adm if x["oob"])
    cross = sum(1 for x in adm if x["cross"] or x["cross_tb"])
    nedge = sum(1 for x in comp if x.get("edge"))
    allc = set()
    for x in adm:
        allc |= x["codes"]
    outside = sorted(allc - set(tp_ref.STATES39))
    sep_bad = sorted(c for c in allc if ((c >> 3) & 1 and not (c >> 4) & 1) or ((c >> 5) & 1 and not (c >> 6) & 1))
    print(f"pairs={len(res)} inadmissible={len(inadm)} (sentinel ok {len(inadm) - len(bad_inadm)}) compared={len(comp)} "
          f"overflow_excluded={len(ov)} ub_endcell={len(ubs)}{' (excluded)' if skip_ub else ''} missing={len(missing)} "
          f"exact_match={nexact} optimal_path={nopt} mismatches={len(bad) + len(bad_inadm)} band_leak={leak} "
          f"tb_oob_pairs={oob} literal_vs_clean={cross} path_on_band_edge={nedge} "
          f"score_range=[{min((x['score'] for x in adm), default=0)},{max((x['score'] for x in adm), default=0)}] "
          f"min_inband_H={min((x['hmin'] for x in adm), default=0)} "
          f"states_seen={len(allc)} outside39={outside[:12]} sep_invalid={sep_bad[:12]}")
    for x in (bad + bad_inadm)[:max_report]:
        print(f"  MISMATCH id={x['id']} exact={x.get('exact')} optimal={x.get('optimal')} ub={x.get('ub')}\n"
              f"    ref   : {x.get('exp', 'INADMISSIBLE')[:300]}\n    kernel: {klines.get(x['id'], '').strip()[:300]}")
    return len(bad) + len(missing) + len(bad_inadm) + (1 if leak or oob or cross else 0)


# ---------------------------------------------------------------- pair generators
def _mutate(s, rng, sub, ins, dele, maxgap=1):
    out = []
    for ch in s:
        u = rng.random()
        if u < dele:
            continue
        if u < dele + sub:
            out.append(rng.choice("ACGT".replace(ch, "")))
        else:
            out.append(ch)
        if rng.random() < ins:
            out.append("".join(rng.choice("ACGT") for _ in range(rng.randint(1, maxgap))))
    return "".join(out)


def band_edges(m, BW, rng):
    """Pairs that push the alignment to the band edges and the admissibility limits: net length difference exactly
    -BW, -BW+1, BW-1, BW-2 and one beyond each (inadmissible); one long indel of BW-1, BW-5 and BW+5 (the last forces
    the optimal path out of the band); gaps at either end; random unrelated pairs at |Q-R| = BW-1."""
    E = []
    base = "".join(rng.choice("ACGT") for _ in range(m))
    for d in (-BW - 1, -BW, -BW + 1, -BW + 2, BW - 2, BW - 1, BW, BW + 1):
        if d >= 0:
            if m - d >= 1:
                E.append((base[:m - d] if rng.random() < 0.5 else base[d:], base))   # Q shorter by d: R - Q = d
        else:
            if m + d >= 1:
                E.append((base, base[:m + d] if rng.random() < 0.5 else base[-d:]))  # R shorter by |d|
    for k in (BW - 5, BW - 1, BW + 5, BW // 2, 3, 21):
        if 1 <= k < m - 2:
            c = rng.randint(1, m - k - 1)
            E.append((base[:c] + base[c + k:], base))   # deletion block of k in query
            E.append((base, base[:c] + base[c + k:]))   # insertion block of k
            # balanced: gap of k one way then k the other way -> path drifts k off the diagonal mid-alignment
            c2 = rng.randint(c, m - k - 1)
            t = base[:c] + base[c + k:c2 + k] + "".join(rng.choice("ACGT") for _ in range(k)) + base[c2 + k:]
            E.append((t[:m], base))
            E.append((base, t[:m]))
    for d in (0, BW - 1, -(BW - 1)):
        a = "".join(rng.choice("ACGT") for _ in range(m))
        b = "".join(rng.choice("ACGT") for _ in range(max(1, min(m, m - d))))
        E.append((a[:max(1, min(m, m + min(d, 0)))], b) if d < 0 else (a, b))
    E.append(("A" * m, "A" * max(1, m - BW + 1)))
    E.append(("A" * max(1, m - BW + 1), "A" * m))
    E.append(("A" * m, "C" * m))
    return [(q, r) for q, r in E if 1 <= len(q) <= m and 1 <= len(r) <= m]


def band_random(n, m, BW, rng):
    """Realistic long-read-like pairs (ONT-ish: 5 % sub, 3 % ins, 3 % del, short gaps) at length m, plus a few
    long indels (minimap2-relevant); the net drift stays well inside the band; trimmed to <= m."""
    out = []
    while len(out) < n:
        L = m if rng.random() < 0.7 else rng.randint(max(1, m // 2), m)
        ref = "".join(rng.choice("ACGT") for _ in range(L))
        qry = _mutate(ref, rng, 0.05, 0.03, 0.03, 3)
        if rng.random() < 0.3:
            k = rng.randint(20, max(21, min(BW // 2, 200)))
            c = rng.randint(0, max(0, len(qry) - k))
            qry = qry[:c] + qry[c + k:] if rng.random() < 0.5 else qry[:c] + "".join(rng.choice("ACGT") for _ in range(k)) + qry[c:]
        qry = qry[:m]
        if rng.random() < 0.5:
            qry, ref = ref, qry
        if admissible(len(qry), len(ref), BW):
            out.append((qry, ref))
    return out


def generate(kind, n, maxlen, BW, seed):
    rng = random.Random(seed)
    if kind == "bandedge":
        out = []
        while len(out) < n:
            out.extend(band_edges(maxlen, BW, rng))
        return out[:n]
    if kind == "bandrand":
        return band_random(n, maxlen, BW, rng)
    if kind in ("tpedge", "tpadv", "mix", "full", "pbsim", "edge", "affedge"):
        return tp_ref.generate(kind, n, maxlen, seed)
    raise ValueError(kind)


def selftest():
    rng = random.Random(5)
    sc = (2, -4, -4, -2, -24, -1)
    nbad = 0
    # 1. BW >= max(Q, R): banded == unbanded tp_ref (stream and score), any PE
    for t in range(60):
        m = rng.choice([7, 16, 33, 64])
        PE = rng.choice([1, 2, 4, 8])
        MAX = ((m + PE - 1) // PE) * PE
        q = "".join(rng.choice("ACGT") for _ in range(rng.randint(1, m)))
        r = _mutate(q, rng, 0.1, 0.05, 0.05, 4)[:MAX] or "A"
        BW = MAX + 3
        res = run_pair(q, r, sc, 16, -30000, PE, BW, MAX, MAX)
        S, P = tp_ref.fill(tp_ref._enc(q), tp_ref._enc(r), *sc, -30000, 16)
        out, n, ub = tp_ref.traceback(P, len(q), len(r), 2 * MAX, True)
        exp = "".join(str(int(x)) for x in out[:n]) + "0"
        ok = res["exp"] == exp and res["score"] == int(S[1, len(q), len(r)]) and res["leak"] == 0 and \
            res["oob"] == 0 and res["cross"] == 0 and not res["cross_tb"]
        if not ok:
            nbad += 1
            print("selftest1 FAIL", q, r, PE, BW, res["exp"], exp, res["score"], int(S[1, len(q), len(r)]), res["leak"], res["oob"], res["cross"])
    # 2. banded score <= unbanded score; literal == clean; no leak; path inside the band
    for t in range(200):
        PE = rng.choice([1, 2, 3, 4, 8, 16])
        MAX = PE * rng.randint(1, 6)
        BW = rng.randint(1, MAX + 2)
        Q = rng.randint(1, MAX)
        R = rng.randint(max(1, Q - BW), min(MAX, Q + BW - 1))
        if not admissible(Q, R, BW):
            continue
        q = "".join(rng.choice("ACGT") for _ in range(Q))
        r = "".join(rng.choice("ACGT") for _ in range(R))
        for perpe in (False, True):
            res = run_pair(q, r, sc, 16, -30000, PE, BW, MAX, MAX, perpe=perpe)
            S, P = tp_ref.fill(tp_ref._enc(q), tp_ref._enc(r), *sc, -30000, 16)
            ok = res["score"] <= int(S[1, Q, R]) and res["leak"] == 0 and res["cross"] == 0 and not res["cross_tb"] \
                and res["oob"] == 0
            if not ok:
                nbad += 1
                print("selftest2 FAIL", PE, MAX, BW, Q, R, perpe, res["score"], int(S[1, Q, R]), res["leak"], res["cross"],
                      res["cross_tb"], res["oob"])
    print("selftest", "PASS" if nbad == 0 else f"FAIL ({nbad})")
    return nbad


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd")
    g = sub.add_parser("gen")
    g.add_argument("--kind", default="bandrand")
    g.add_argument("--n", type=int, default=1000)
    g.add_argument("--maxlen", type=int, default=256)
    g.add_argument("--bw", type=int, required=True)
    g.add_argument("--seed", type=int, default=1)
    g.add_argument("-o", required=True)
    c = sub.add_parser("check")
    c.add_argument("pairs")
    c.add_argument("kernel")
    c.add_argument("--maxlen", type=int, required=True)
    c.add_argument("--pe", type=int, required=True)
    c.add_argument("--bw", type=int, required=True)
    c.add_argument("--pen", default="2,-4,-4,-2,-24,-1")
    c.add_argument("--int-bits", type=int, default=16)
    c.add_argument("--ninf", type=int, default=None)
    c.add_argument("--ub-state", default="mm", choices=["mm", "skip"])
    c.add_argument("--scheme", default="bin", choices=["bin", "perpe"])
    c.add_argument("--no-optimal", action="store_true")
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "gen":
        nw_ref.write_pairs(generate(a.kind, a.n, a.maxlen, a.bw, a.seed), a.o)
    elif a.cmd == "check":
        ninf = a.ninf if a.ninf is not None else {12: -1024, 16: -30000, 20: -65536}[a.int_bits]
        sc = tuple(int(x) for x in a.pen.split(","))
        sys.exit(1 if check(a.pairs, a.kernel, a.maxlen, a.pe, a.bw, sc, a.int_bits, ninf, a.ub_state,
                            perpe=a.scheme == "perpe", want_opt=not a.no_optimal) else 0)
    elif a.cmd == "selftest":
        sys.exit(1 if selftest() else 0)
    else:
        ap.print_help()


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Independent Smith-Waterman-Gotoh reference for the DP-HLS `local_affine` kernel (notes/local_affine/RESULTS.md).

Mirrors third_party/DP-HLS/kernels/local_affine/kernel_local_affine.cpp + the DP-HLS framework literally
(do not "fix" it). Layers 0 = I (from left), 1 = H (main), 2 = D (from up).
  Iopen = H(i,j-1) + open + extend      Iext = I(i,j-1) + step       (step = extend in kernels/local_affine;
  Dopen = H(i-1,j) + open + extend      Dext = D(i-1,j) + step        --step open mirrors the compile_configs copy)
  I = Iopen > Iext ? Iopen : Iext (ties -> extend), D likewise
  M = H(i-1,j-1) + (q==r ? match : mismatch)
  H = max(I > D ? I : D, M), then H = H >= 0 ? H : 0
  pointer bits[1:0] = LEFT(1) if H==I, else UP(3) if H==D, else DIAG(2). The kernel's PH (0) branch is dead code:
      `else if (max_value == write_score[1])` is always true because write_score[1] = max_value, so a clamped cell
      reads DIAG (or LEFT/UP if I or D is exactly 0). bit 2 (TB_IMAT) = !(Iopen > Iext), bit 3 = !(Dopen > Dext).
  boundary (InitializeScores): row -1 = {I 0, H 0, D NINF}; column -1 = {I NINF, H 0, D 0}; corner H = 0.
  max cell (UpdatePEMaximum strict '>' per PE in (chunk, column) order, then ReductionMaxScores strict '>' from PE 0):
      among tied maxima the one with min (i % PE, i // PE, j)   [same rule as tools/sw_ref.py --tie dphls]
  traceback (TracebackFixedSize + LocalAffine::Traceback): StateInit from bits[1:0] at the max cell
      (DIAG -> MM, UP -> DEL, LEFT -> INS); per step read the cell's pointer, StateMapping emits
      MM: DIAG -> 2 (move diag), UP -> 4 (NULL, state DEL), LEFT -> 4 (NULL, state INS), [PH -> 0, unreachable];
      DEL: 3 (move up), state stays DEL iff bit 3 else MM;  INS: 1 (move left), stays INS iff bit 2 else MM;
      stop after the step emitted at a cell with i == 0 or j == 0; then a terminating 0.
      Because PH is never written, every stock path runs to row 0 or column 0 (not to the local start).
  Scores wrap like ap_fixed<16, int_bits> (int_bits 12, 16 with LONG_TILE).
--stop clamp | zero (2026-11-30, notes/swg_stop/NOTES.md): true Smith-Waterman-Gotoh walk. The cell's pointer gets
  bits[1:0] = 0 (STOP; bits 2 / 3 kept) where H is clamped (max(I, D, M) < 0: clamp) or wherever H = 0 (zero). Same
  fill, max cell and tie rules as above; the walk: MM at a STOP cell ends the path (no code), DIAG emits 2, UP / LEFT
  emit 4 and switch state (no move, never a stop); DEL emits 3, INS emits 1. The walk ends after the step whose move
  leaves the matrix (DIAG at i == 0 or j == 0, DEL at i == 0, INS at j == 0; the border H is 0), not at the first
  cell on row 0 / column 0. A max cell that is itself STOP (best = 0) gives the empty path "0".
Output line (tb_local_affine.cpp format): "<id> <score> <tb_i> <tb_j> 0 <stream incl. final 0>".

CLI:
  swg_ref.py gen --kind sw|mix|full|edge|affedge|pbsim|adv --n N --maxlen L --seed S -o pairs.txt
  swg_ref.py oracle pairs.txt -o ref.txt --pe P [--match 2 --mismatch -3 --open -2 --extend -1 --step E --int-bits 12]
  swg_ref.py compare a.txt b.txt [--ignore-score]
"""
import argparse
import os
import random
import sys

import numpy as np
from numba import njit

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nw_ref  # noqa: E402  dataset helpers
import sw_ref  # noqa: E402  local workload generator + compare
import affine_ref  # noqa: E402  affine edge cases

ENC = {c: k for k, c in enumerate("ACGT")}


# ----------------------------------------------------------------------------- datasets
def adversarial(n, maxlen, seed):
    """Tie-heavy / clamp-heavy pairs: homopolymers, short repeats, I == 0 / D == 0 at clamped cells, long gaps,
    gap-after-gap (insertion right after deletion), lengths around chunk boundaries."""
    rng = random.Random(seed)
    out = []
    units = ["A", "AT", "AC", "AAT", "ACG", "AACC", "AAAC", "ACGT"]
    while len(out) < n:
        x = rng.random()
        if x < 0.25:  # repeats of different units, random lengths
            u1, u2 = rng.choice(units), rng.choice(units)
            q = (u1 * maxlen)[: rng.randint(1, maxlen)]
            r = (u2 * maxlen)[: rng.randint(1, maxlen)]
        elif x < 0.45:  # short exact matches of length 1..3 (score 2..6 -> I/D == 0 next to them) in noise
            base = "".join(rng.choice("ACGT") for _ in range(maxlen))
            q = base[: rng.randint(1, maxlen)]
            r = "".join(c if rng.random() < 0.3 else rng.choice("ACGT") for c in base)[: rng.randint(1, maxlen)]
        elif x < 0.65:  # identical with an insertion right after a deletion (I after D), several sizes
            m = rng.randint(4, maxlen)
            base = "".join(rng.choice("ACGT") for _ in range(m))
            a = rng.randint(0, m - 2)
            k1, k2 = rng.randint(1, max(1, m // 8)), rng.randint(1, max(1, m // 8))
            q = (base[:a] + base[a + k1:])[:maxlen]
            r = (base[:a] + "".join(rng.choice("ACGT") for _ in range(k2)) + base[a:])[:maxlen]
        elif x < 0.80:  # lengths at chunk boundaries (multiples of small PE counts, +-1)
            pe = rng.choice([4, 8, 16, 32, 64, 128])
            lq = max(1, min(maxlen, pe * rng.randint(1, max(1, maxlen // pe)) + rng.choice([-1, 0, 1])))
            lr = max(1, min(maxlen, rng.randint(1, maxlen)))
            q = "".join(rng.choice("ACGT") for _ in range(lq))
            r = nw_ref._pbsim_like(rng, q, err=rng.choice([0.05, 0.15, 0.3]))[:lr] or q[:lr]
        else:  # one long gap in a long match
            m = rng.randint(8, maxlen)
            base = "".join(rng.choice("ACGT") for _ in range(m))
            k = rng.randint(1, max(1, m // 2))
            c = rng.randint(0, m - k)
            q, r = (base[:c] + base[c + k:]) or base, base
            if rng.random() < 0.5:
                q, r = r, q
        if q and r:
            out.append((q[:maxlen], r[:maxlen]))
    return out


def generate(kind, n, maxlen, seed):
    if kind == "sw":
        return sw_ref.generate("sw", n, maxlen, seed)
    if kind == "adv":
        return adversarial(n, maxlen, seed)
    if kind == "affedge":
        return affine_ref.generate("affedge", n, maxlen, seed)
    if kind == "edge":
        return sw_ref.sw_edge_cases(maxlen)
    return nw_ref.generate(kind, n, maxlen, seed)


# ----------------------------------------------------------------------------- reference core
@njit(cache=True)
def _w(v, span, half):
    return ((v + half) % span) - half


@njit(cache=True)
def swg_core(q, r, pe, match, mismatch, opn, ext, step, ninf, int_bits, out, stats, stop=0):
    span = 1 << int_bits
    half = 1 << (int_bits - 1)
    Q, R = q.shape[0], r.shape[0]
    H = np.zeros((Q + 1, R + 1), np.int64)
    I = np.zeros((Q + 1, R + 1), np.int64)
    D = np.zeros((Q + 1, R + 1), np.int64)
    P = np.zeros((Q, R), np.int8)
    for j in range(R + 1):  # row -1
        I[0, j] = 0
        H[0, j] = 0
        D[0, j] = ninf
    for i in range(1, Q + 1):  # column -1
        I[i, 0] = ninf
        H[i, 0] = 0
        D[i, 0] = 0
    H[0, 0] = 0  # corner (only its H is read, as diagonal)
    best = -(1 << 40)
    bi, bj = 0, 0
    for i in range(Q):
        for j in range(R):
            io = _w(H[i + 1, j] + opn + ext, span, half)
            ie = _w(I[i + 1, j] + step, span, half)
            do = _w(H[i, j + 1] + opn + ext, span, half)
            de = _w(D[i, j + 1] + step, span, half)
            iob = io > ie
            dob = do > de
            iv = io if iob else ie
            dv = do if dob else de
            m = _w(H[i, j] + (match if q[i] == r[j] else mismatch), span, half)
            mx = iv if iv > dv else dv
            mx = mx if mx > m else m
            clamped = mx < 0
            mx = mx if mx >= 0 else 0
            if mx == iv:
                d = 1
            elif mx == dv:
                d = 3
            else:
                d = 2
            if clamped:
                stats[0] += 1
            elif mx == 0 and d != 2:
                stats[1] += 1  # H == 0 from I or D exactly 0 (LEFT/UP at a zero cell, the tie the clamp does not touch)
            I[i + 1, j + 1] = iv
            D[i + 1, j + 1] = dv
            H[i + 1, j + 1] = mx
            if stop == 1 and clamped:
                d = 0  # --stop clamp: STOP (bits[1:0] = 0) where H is clamped to 0
            elif stop == 2 and mx == 0:
                d = 0  # --stop zero: STOP wherever H = 0
            P[i, j] = d + (0 if iob else 4) + (0 if dob else 8)
            if mx > best:
                best = mx; bi = i; bj = j
            elif mx == best:
                if (i % pe < bi % pe) or (i % pe == bi % pe and (i // pe < bi // pe or (i // pe == bi // pe and j < bj))):
                    bi = i; bj = j
    # traceback
    i, j = bi, bj
    d0 = P[i, j] & 3
    if stop != 0:  # true SWG walk (see the --stop note in the docstring)
        state = 0 if d0 == 2 or d0 == 0 else (2 if d0 == 3 else 1)
        k = 0
        cap = out.shape[0] - 1
        while True:
            p = P[i, j]
            if state == 0:
                d = p & 3
                if d == 0:
                    break  # STOP: the local start (no code; the terminating 0 follows)
                if d == 2:
                    nav = 2
                    fin = i == 0 or j == 0
                elif d == 3:
                    state = 2
                    nav = 4
                    fin = False
                else:
                    state = 1
                    nav = 4
                    fin = False
            elif state == 2:
                nav = 3
                fin = i == 0
                if (p >> 3) & 1 == 0:
                    state = 0
            else:
                nav = 1
                fin = j == 0
                if (p >> 2) & 1 == 0:
                    state = 0
            if k < cap:
                out[k] = nav
            k += 1
            if nav == 4:
                stats[2] += 1
            if fin:
                break  # the move leaves the matrix (the border H is 0)
            if nav == 1:
                j -= 1
            elif nav == 3:
                i -= 1
            elif nav == 2:
                i -= 1
                j -= 1
        if k < cap:
            out[k] = 0
        k += 1
        return best, bi, bj, k
    state = 0 if d0 == 2 else (2 if d0 == 3 else 1)  # MM=0 INS=1 DEL=2
    k = 0
    cap = out.shape[0] - 1
    while True:
        p = P[i, j]
        if state == 0:
            d = p & 3
            if d == 2:
                nav = 2
            elif d == 3:
                state = 2
                nav = 4
            elif d == 1:
                state = 1
                nav = 4
            else:
                nav = 0
        elif state == 2:
            nav = 3
            if (p >> 3) & 1 == 0:
                state = 0
        else:
            nav = 1
            if (p >> 2) & 1 == 0:
                state = 0
        if k < cap:
            out[k] = nav
        k += 1
        if nav == 4:
            stats[2] += 1
        if nav == 0:
            break
        if i <= 0 or j <= 0:
            break
        if nav == 1:
            j -= 1
        elif nav == 3:
            i -= 1
        elif nav == 2:
            i -= 1
            j -= 1
    if k < cap:
        out[k] = 0
    k += 1
    return best, bi, bj, k


def align(q, r, pe, sc, int_bits, ninf, cap, stop=0):
    qa = np.array([ENC[c] for c in q], np.int8)
    ra = np.array([ENC[c] for c in r], np.int8)
    out = np.zeros(cap + 1, np.int8)
    stats = np.zeros(4, np.int64)
    match, mismatch, opn, ext, step = sc
    s, bi, bj, k = swg_core(qa, ra, pe, match, mismatch, opn, ext, step, ninf, int_bits, out, stats, stop)
    overflow = k > cap
    stream = "".join(str(int(v)) for v in out[:min(k, cap)])
    return s, bi, bj, stream, overflow, stats


def _worker(args):
    lines, pe, sc, ib, ninf, cap, base, stop = args
    res = []
    for n, (q, r) in enumerate(lines):
        s, bi, bj, st, ov, stats = align(q, r, pe, sc, ib, ninf, cap, stop)
        res.append((base + n, s, bi, bj, st, ov, stats, len(q) * len(r), len(q) > pe))
    return res


def run_oracle(pairs, pe, sc, ib, ninf, cap, jobs=None, stop=0):
    import multiprocessing as mp
    jobs = jobs or min(len(os.sched_getaffinity(0)), 16)
    per = max(1, -(-len(pairs) // (jobs * 4)))
    tasks = [(pairs[i:i + per], pe, sc, ib, ninf, cap, i, stop) for i in range(0, len(pairs), per)]
    align("A", "A", pe, sc, ib, ninf, cap, stop)  # compile before forking
    with mp.Pool(jobs) as pool:
        out = []
        for part in pool.imap(_worker, tasks):
            out.extend(part)
    return out


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    g = sub.add_parser("gen")
    g.add_argument("--kind", default="sw", choices=["sw", "mix", "full", "edge", "affedge", "pbsim", "adv"])
    g.add_argument("--n", type=int, default=1000); g.add_argument("--maxlen", type=int, default=256)
    g.add_argument("--seed", type=int, default=1); g.add_argument("-o", required=True)
    o = sub.add_parser("oracle")
    o.add_argument("pairs"); o.add_argument("-o", required=True); o.add_argument("--pe", type=int, required=True)
    o.add_argument("--match", type=int, default=2); o.add_argument("--mismatch", type=int, default=-3)
    o.add_argument("--open", type=int, default=-2); o.add_argument("--extend", type=int, default=-1)
    o.add_argument("--step", type=int, default=None, help="extension step (default = --extend; --step <open> for compile_configs)")
    o.add_argument("--int-bits", type=int, default=12); o.add_argument("--ninf", type=int, default=None)
    o.add_argument("--maxlen", type=int, required=True, help="kernel MAX length (traceback buffer = 2*maxlen)")
    o.add_argument("--stats", help="write the coverage summary here too")
    o.add_argument("--stop", choices=["none", "clamp", "zero"], default="none",
                   help="none = DP-HLS local_affine walk (default); clamp / zero = true SWG walk (docstring)")
    c = sub.add_parser("compare")
    c.add_argument("a"); c.add_argument("b"); c.add_argument("--ignore-score", action="store_true")
    a = ap.parse_args()
    if a.cmd == "gen":
        sw_ref.write_pairs(generate(a.kind, a.n, a.maxlen, a.seed), a.o)
    elif a.cmd == "oracle":
        pairs = sw_ref.read_pairs(a.pairs)
        ninf = a.ninf if a.ninf is not None else (-30000 if a.int_bits >= 16 else -1024)
        step = a.extend if a.step is None else a.step
        res = run_oracle(pairs, a.pe, (a.match, a.mismatch, a.open, a.extend, step), a.int_bits, ninf, 2 * a.maxlen,
                         stop={"none": 0, "clamp": 1, "zero": 2}[a.stop])
        nov = 0
        with open(a.o, "w") as f:
            for (i, s, bi, bj, st, ov, *_r) in res:
                if ov:
                    nov += 1
                    st = "OVERFLOW"
                f.write(f"{i} {s} {bi} {bj} 0 {st}\n")
        tot = np.sum([x[6] for x in res], axis=0)
        cells = sum(x[7] for x in res)
        summ = (f"pairs={len(res)} cells={cells} clamped_cells={tot[0]} ({100.0 * tot[0] / max(cells, 1):.1f}%) "
                f"zero_cells_LEFT_UP={tot[1]} null_steps={tot[2]} overflow={nov} "
                f"multi_chunk_pairs={sum(1 for x in res if x[8])} "
                f"mean_stream_len={np.mean([len(x[4]) for x in res]):.1f} score_range=[{min(x[1] for x in res)},{max(x[1] for x in res)}]")
        print(summ)
        if a.stats:
            with open(a.stats, "w") as f:
                f.write(summ + "\n")
    elif a.cmd == "compare":
        sys.exit(1 if sw_ref.compare(a.a, a.b, a.ignore_score) else 0)


if __name__ == "__main__":
    main()

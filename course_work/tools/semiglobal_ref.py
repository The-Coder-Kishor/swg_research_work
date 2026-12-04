#!/usr/bin/env python3
"""Independent semi-global (short-long: read vs reference) linear-gap reference for DP-HLS
`semi_global_linear_short_long`, reproducing the kernel's observable output exactly (line format of
dphls_semiglobal_*/tb/tb_semiglobal.cpp):
    "<id> <score> <tb_i> <tb_j> 0 <stream>"
where the stream is the traceback navigation from the start cell (AL_INS=1, AL_MMI=2, AL_DEL=3) terminated by 0.

Kernel semantics reproduced (third_party/DP-HLS/kernels/semi_global_linear_short_long + dphls/src):
  * query = rows (i), reference = columns (j). Column -1: H(i,-1) = (i+1)*gap (the query is aligned end to end);
    row -1: H(-1,j) = 0 (free leading reference); H(-1,-1) = 0.
  * cell: ins = H(i,j-1)+gap, del = H(i-1,j)+gap, mm = H(i-1,j-1)+(match|mismatch); pointer LEFT first, DIAG only if
    strictly greater, UP only if strictly greater (tie priority LEFT > DIAG > UP). Pointers are never TB_PH (0).
  * start cell: the maximum of the last row (i = Q-1; free trailing reference). UpdatePEMaximum updates only the PE that
    holds row Q-1, with strict '>' in wavefront order, so among tied maxima the smallest j wins; the PE reduction is
    irrelevant (every other PE pack stays NINF).
  * traceback: emit the cell's navigation; stop after a cell with i==0 or j==0 (NextAddressFixedSize boundary check);
    a final 0 is appended. The leading reference / query overhang is not emitted (same as the stock kernel).
  * scores wrap like ap_fixed<16, int_bits> (no wrap occurs at L<=256 / 12 bits or L<=2048 / 16 bits, match 2).
  * --tie last: deliberately wrong start rule (largest j among tied maxima), used only by the mutation test.

CLI:
  semiglobal_ref.py gen    --kind map --n 5000 --maxlen 256 --seed 1 -o pairs.txt
       kinds: map (mapper-shaped), sgtie (tie-heavy), sgedge (edge cases), and nw_ref's mix/full/pbsim/edge
  semiglobal_ref.py oracle pairs.txt -o ref.txt [--match 2 --mismatch -3 --gap -1 --int-bits 12] [--stats f]
  semiglobal_ref.py compare a.txt b.txt [--ignore-score]
  semiglobal_ref.py selftest           # numba core vs a plain-python implementation
"""
import argparse
import os
import random
import sys

import numpy as np
from numba import njit

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nw_ref  # noqa: E402  (dataset helpers only)

ALPHA = "ACGT"
ENC = {c: k for k, c in enumerate(ALPHA)}


# ----------------------------------------------------------------------------- datasets
def _rs(rng, n):
    return "".join(rng.choice(ALPHA) for _ in range(n))


def sg_edge_cases(m):
    E = list(nw_ref.edge_cases(m))
    h = max(1, m // 2)
    E += [
        ("A", "A" * m),                                   # every last-row cell ties: smallest j must win
        ("AC", "AC" * (m // 2)),                          # periodic reference, many tied maxima
        ("ACG", ("ACG" * m)[:m]),
        ("A" * h, "A" * m),                               # read shorter than a homopolymer reference
        ("C" * h, "A" * m),                               # no match: query-gap / mismatch path, ties at j
        ("A" * m, "A"),                                   # query longer than reference
        ("A" * m, "C"),
        ("G" * m, "G" * h),
        ("ACGT" * (m // 8) if m >= 8 else "A", "ACGT" * (m // 4)),   # read = reference prefix
        ("TTTT", "A" * (m - 4) + "TTTT"),                 # read at the very end of the reference
        ("TTTT", "TTTT" + "A" * (m - 4)),                 # read at the very start
        ("T", "C"), ("T", "T"),
    ]
    return [(q[:m], r[:m]) for q, r in E if q and r]


def _map_pair(rng, maxlen):
    """Read (query) = noisy copy of a reference window, possibly overhanging either reference end."""
    R = maxlen if rng.random() < 0.6 else rng.randint(1, maxlen)
    ref = _rs(rng, R)
    rl = rng.randint(1, maxlen)
    a = rng.randint(-rl // 4, max(0, R - 1))
    core = ref[max(0, a): max(0, a) + rl]
    if not core:
        core = ref[-1:]
    err = rng.choice([0.0, 0.02, 0.05, 0.15, 0.30])
    q = nw_ref._pbsim_like(rng, core, err=err) if err else core
    x = rng.random()
    if x < 0.15:                      # overhang left of the reference start
        q = _rs(rng, rng.randint(1, 16)) + q
    elif x < 0.30:                    # overhang right of the reference end
        q = q + _rs(rng, rng.randint(1, 16))
    q = q[:maxlen] or "A"
    return q, ref


def generate(kind, n, maxlen, seed):
    if kind == "sgedge":
        return sg_edge_cases(maxlen)
    if kind not in ("map", "sgtie"):
        return nw_ref.generate(kind, n, maxlen, seed)
    rng = random.Random(seed)
    pairs = []
    E = sg_edge_cases(maxlen)
    while len(pairs) < n:
        x = rng.random()
        if kind == "map":
            if x < 0.80:
                pairs.append(_map_pair(rng, maxlen))
            elif x < 0.90:            # unrelated read / reference, random lengths
                pairs.append((_rs(rng, rng.randint(1, maxlen)), _rs(rng, rng.randint(1, maxlen))))
            elif x < 0.97:            # low complexity: repeats give many tied last-row maxima
                unit = rng.choice(["A", "AT", "AC", "AAT", "ACG", "AACC"])
                ref = (unit * maxlen)[: rng.randint(1, maxlen)]
                q = (rng.choice([unit, unit[::-1], "T"]) * maxlen)[: rng.randint(1, max(1, len(ref)))]
                pairs.append((q, ref))
            else:
                pairs.append(E[rng.randrange(len(E))])
        else:  # sgtie: short periodic reads vs periodic / homopolymer references
            unit = rng.choice(["A", "AT", "AC", "AAT", "ACG", "AACC", "C"])
            ref = (unit * maxlen)[: rng.randint(1, maxlen)]
            ql = rng.randint(1, min(maxlen, rng.choice([4, 16, 64, maxlen])))
            q = (rng.choice([unit, unit[::-1], "G", "TA"]) * maxlen)[:ql]
            if rng.random() < 0.3:
                q = nw_ref._pbsim_like(rng, q, err=0.1)[:maxlen] or q
            pairs.append((q, ref))
    pairs[: len(E)] = E[: min(len(E), n)]  # every edge case at least once
    return pairs


def write_pairs(pairs, path):
    with open(path, "w") as f:
        for q, r in pairs:
            f.write(f"{q} {r}\n")


def read_pairs(path):
    with open(path) as f:
        return [tuple(l.split()) for l in f if l.strip()]


# ----------------------------------------------------------------------------- reference core
@njit(cache=True)
def _wrap(v, span, half):
    return ((v + half) % span) - half


@njit(cache=True)
def sg_core(q, r, match, mismatch, gap, tie_last, int_bits, out):
    """Fill + last-row max + traceback. Returns (score, tb_i, tb_j, stream_len, n_tied_max, end_row0, end_col0)."""
    span = 1 << int_bits
    half = 1 << (int_bits - 1)
    Q, R = q.shape[0], r.shape[0]
    H = np.zeros((Q + 1, R + 1), np.int64)
    P = np.zeros((Q, R), np.int8)
    for i in range(Q):
        H[i + 1, 0] = _wrap(H[i, 0] + gap, span, half)   # column -1: (i+1)*gap; row -1 stays 0
    for i in range(Q):
        for j in range(R):
            ins = _wrap(H[i + 1, j] + gap, span, half)
            dl = _wrap(H[i, j + 1] + gap, span, half)
            mm = _wrap(H[i, j] + (match if q[i] == r[j] else mismatch), span, half)
            mv = ins
            p = 1
            if mv < mm:
                mv = mm
                p = 2
            if mv < dl:
                mv = dl
                p = 3
            H[i + 1, j + 1] = mv
            P[i, j] = p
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
    i, j = Q - 1, bj
    k = 0
    while True:
        nav = P[i, j]
        out[k] = nav
        k += 1
        if i <= 0 or j <= 0:
            break
        if nav == 1:
            j -= 1
        elif nav == 3:
            i -= 1
        else:
            i -= 1
            j -= 1
    out[k] = 0
    k += 1
    return best, Q - 1, bj, k, ntie, (1 if i == 0 and j > 0 else 0), (1 if j == 0 else 0)


def align(q, r, match=2, mismatch=-3, gap=-1, tie="dphls", int_bits=12):
    qa = np.array([ENC[c] for c in q], np.int8)
    ra = np.array([ENC[c] for c in r], np.int8)
    out = np.zeros(len(q) + len(r) + 2, np.int8)
    s, bi, bj, k, nt, er, ec = sg_core(qa, ra, match, mismatch, gap, tie == "last", int_bits, out)
    stream = "".join(str(int(v)) for v in out[:k])
    return s, bi, bj, stream, nt, er, ec


def _worker(args):
    lines, match, mismatch, gap, tie, int_bits, base = args
    res = []
    for n, (q, r) in enumerate(lines):
        s, bi, bj, st, nt, er, ec = align(q, r, match, mismatch, gap, tie, int_bits)
        res.append((base + n, s, bi, bj, st, nt, er, ec, len(q) * len(r), len(r)))
    return res


def run_oracle(pairs, match, mismatch, gap, tie, int_bits, jobs=None):
    import multiprocessing as mp
    jobs = jobs or min(len(os.sched_getaffinity(0)), 16)
    per = max(1, -(-len(pairs) // (jobs * 4)))
    tasks = [(pairs[i:i + per], match, mismatch, gap, tie, int_bits, i) for i in range(0, len(pairs), per)]
    align("A", "A")  # compile once before forking
    with mp.Pool(jobs) as pool:
        out = []
        for part in pool.imap(_worker, tasks):
            out.extend(part)
    return out


def parse(path):
    d = {}
    with open(path) as f:
        for l in f:
            t = l.split()
            if t:
                d[int(t[0])] = (int(t[1]), int(t[2]), int(t[3]), t[5])
    return d


def compare(a, b, ignore_score=False, max_report=8):
    A, B = parse(a), parse(b)
    bad = []
    for i, va in A.items():
        vb = B.get(i)
        if vb is None or (va[1:] if ignore_score else va) != (vb[1:] if ignore_score else vb):
            bad.append(i)
    print(f"pairs={len(A)} other_lines={len(B)} mismatches={len(bad)}{' (score ignored)' if ignore_score else ''}")
    for i in bad[:max_report]:
        print(f"  MISMATCH id={i}\n    {a}: {A[i]}\n    {b}: {B.get(i)}")
    return len(bad)


# ----------------------------------------------------------------------------- plain python (selftest)
def py_align(q, r, match=2, mismatch=-3, gap=-1):
    Q, R = len(q), len(r)
    H = [[0] * (R + 1) for _ in range(Q + 1)]
    for i in range(Q):
        H[i + 1][0] = (i + 1) * gap
    P = [[0] * R for _ in range(Q)]
    for i in range(Q):
        for j in range(R):
            c = [(H[i + 1][j] + gap, 1), (H[i][j] + (match if q[i] == r[j] else mismatch), 2), (H[i][j + 1] + gap, 3)]
            mv, p = c[0]
            for v, pp in c[1:]:
                if mv < v:
                    mv, p = v, pp
            H[i + 1][j + 1], P[i][j] = mv, p
    last = H[Q][1:]
    bj = last.index(max(last))
    i, j, s = Q - 1, bj, ""
    while True:
        s += str(P[i][j])
        if i <= 0 or j <= 0:
            break
        i, j = (i, j - 1) if P[i][j] == 1 else ((i - 1, j) if P[i][j] == 3 else (i - 1, j - 1))
    return max(last), Q - 1, bj, s + "0"


def selftest():
    pairs = generate("map", 400, 48, 7) + generate("sgtie", 200, 48, 8) + sg_edge_cases(48)
    bad = 0
    for q, r in pairs:
        a = align(q, r)[:4]
        b = py_align(q, r)
        bad += a != b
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
    o.add_argument("pairs"); o.add_argument("-o", required=True)
    o.add_argument("--pe", type=int, default=0, help="accepted for runner symmetry; the result does not depend on PE")
    o.add_argument("--tie", choices=["dphls", "last"], default="dphls")
    o.add_argument("--match", type=int, default=2); o.add_argument("--mismatch", type=int, default=-3)
    o.add_argument("--gap", type=int, default=-1); o.add_argument("--int-bits", type=int, default=12)
    o.add_argument("--stats", help="write coverage stats here")
    c = sub.add_parser("compare")
    c.add_argument("a"); c.add_argument("b"); c.add_argument("--ignore-score", action="store_true")
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "gen":
        write_pairs(generate(a.kind, a.n, a.maxlen, a.seed), a.o)
    elif a.cmd == "oracle":
        pairs = read_pairs(a.pairs)
        res = run_oracle(pairs, a.match, a.mismatch, a.gap, a.tie, a.int_bits)
        with open(a.o, "w") as f:
            for (i, s, bi, bj, st, *_r) in res:
                f.write(f"{i} {s} {bi} {bj} 0 {st}\n")
        cells = sum(x[8] for x in res)
        tied = sum(1 for x in res if x[5] > 1)
        free_suffix = sum(1 for x in res if x[3] < x[9] - 1)
        summ = (f"pairs={len(res)} cells={cells} tied_lastrow_max_pairs={tied} "
                f"start_before_last_col={free_suffix} end_on_row0_with_j>0={sum(x[6] for x in res)} "
                f"end_on_col0={sum(x[7] for x in res)} multi_chunk_pairs(PE={a.pe})="
                f"{sum(1 for p in pairs if a.pe and len(p[0]) > a.pe)}")
        print(summ)
        if a.stats:
            with open(a.stats, "w") as f:
                f.write(summ + "\n")
    elif a.cmd == "compare":
        sys.exit(1 if compare(a.a, a.b, a.ignore_score) else 0)
    elif a.cmd == "selftest":
        sys.exit(0 if selftest() else 1)


if __name__ == "__main__":
    main()

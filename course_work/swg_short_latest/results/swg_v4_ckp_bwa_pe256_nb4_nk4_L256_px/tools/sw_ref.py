#!/usr/bin/env python3
"""Independent Smith-Waterman (local linear) reference for DP-HLS `local_linear`, with a configurable tie rule.

Reproduces the DP-HLS kernel's observable output exactly (line format of dphls_local/tb/tb_local_linear.cpp):
    "<id> <score> <tb_i> <tb_j> 0 <stream>"
where the stream is the traceback navigation from the max cell (AL_INS=1, AL_MMI=2, AL_DEL=3) terminated by 0.

Kernel semantics reproduced (verified against third_party/DP-HLS/kernels/local_linear + dphls/src):
  * cell: ins = H(i,j-1)+gap, del = H(i-1,j)+gap, mm = H(i-1,j-1)+(match|mismatch); pointer LEFT first, DIAG only
    if strictly greater, UP only if strictly greater (tie priority LEFT > DIAG > UP); then
      tie='dphls' (stock):   END iff max < 0  (a 0 candidate keeps its direction)
      tie='zero'  (variant a): END iff max <= 0 ("0 wins ties", shortest local alignment)
    H = max(...) clamped to 0 on END. Row -1 / column -1 are 0.
  * max cell: per PE (row class i % PE) strict '>' in (chunk, wavefront) order, then strict '>' across PEs from PE 0,
    i.e. among tied maxima: min i%PE, then min i//PE, then min j.
  * traceback: emit the cell's navigation; stop after a cell whose pointer is END or whose i==0 or j==0
    (NextAddressFixedSize boundary check); a final 0 is appended.
  * scores wrap like ap_fixed<16, int_bits> (no wrap occurs at L<=256 / 12 bits or L<=2048 / 16 bits with match 2).

CLI:
  sw_ref.py gen    --kind sw --n 5000 --maxlen 256 --seed 1 -o pairs.txt
  sw_ref.py oracle pairs.txt -o ref.txt --pe 8 [--tie dphls|zero] [--match 2 --mismatch -3 --gap -1 --int-bits 12]
  sw_ref.py compare a.txt b.txt [--ignore-score]
  sw_ref.py stats pairs.txt ref.txt          # END-cell share, zero-tie counts etc. (dataset coverage)
"""
import argparse
import os
import random
import sys

import numpy as np
from numba import njit

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import nw_ref  # noqa: E402  (dataset helpers only: pbsim-like noise, edge cases)

ALPHA = "ACGT"
ENC = {c: k for k, c in enumerate(ALPHA)}


# ----------------------------------------------------------------------------- datasets
def _rs(rng, n):
    return "".join(rng.choice(ALPHA) for _ in range(n))


def sw_edge_cases(m):
    E = list(nw_ref.edge_cases(m))
    E += [
        ("A" * m, "A" * m),
        ("C" * m, "G" * m),                                     # no match anywhere: every cell END, max = (0,0)
        ("A" * (m // 2) + "C" * (m // 2), "C" * (m // 2) + "A" * (m // 2)),
        ("ACGT" * (m // 4), "ACGT" * (m // 4)),
        ("G" * m, "G"), ("G", "G" * m),
        ("AC" * (m // 2), "CA" * (m // 2)),
        ("A" * m, "AC" * (m // 2)),
    ]
    return [(q[:m], r[:m]) for q, r in E if q and r]


def generate(kind, n, maxlen, seed):
    """kind 'sw': mixed local-alignment workload (dissimilar, identical, embedded cores, noisy, tie-heavy, edge)."""
    if kind != "sw":
        return nw_ref.generate(kind, n, maxlen, seed)
    rng = random.Random(seed)
    pairs = []
    E = sw_edge_cases(maxlen)
    while len(pairs) < n:
        x = rng.random()
        if x < 0.25:   # dissimilar random pairs, random lengths: mostly END cells
            q, r = _rs(rng, rng.randint(1, maxlen)), _rs(rng, rng.randint(1, maxlen))
        elif x < 0.35:  # identical
            q = _rs(rng, rng.randint(1, maxlen)); r = q
        elif x < 0.60:  # shared core (possibly noisy) embedded in random flanks: the canonical SW case
            core_len = rng.randint(1, maxlen)
            core = _rs(rng, core_len)
            c2 = nw_ref._pbsim_like(rng, core, err=rng.choice([0.0, 0.05, 0.15, 0.30]))[:maxlen] or core
            def emb(c):
                room = maxlen - len(c)
                a = rng.randint(0, room); b = rng.randint(0, room - a)
                return _rs(rng, a) + c + _rs(rng, b)
            q, r = emb(core), emb(c2)
        elif x < 0.80:  # noisy copy (PBSIM2-like, 30 % error), full or random length
            r = _rs(rng, rng.randint(1, maxlen))
            q = nw_ref._pbsim_like(rng, r)[:maxlen] or r
        elif x < 0.95:  # low complexity / tie-heavy (homopolymers, dinucleotide repeats)
            unit = rng.choice(["A", "AT", "AC", "AAT", "ACG", "AACC"])
            unit2 = rng.choice([unit, unit[::-1], "T", "CA"])
            q = (unit * maxlen)[: rng.randint(1, maxlen)]
            r = (unit2 * maxlen)[: rng.randint(1, maxlen)]
        else:
            q, r = E[rng.randrange(len(E))]
        pairs.append((q, r))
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
def sw_core(q, r, pe, match, mismatch, gap, zero_wins, int_bits, out):
    """Fill + max + traceback. Returns (score, tb_i, tb_j, stream_len, n_end_cells, n_zero_dir_cells, ended_on_END); stream in out."""
    span = 1 << int_bits
    half = 1 << (int_bits - 1)
    Q, R = q.shape[0], r.shape[0]
    H = np.zeros((Q + 1, R + 1), np.int64)
    P = np.zeros((Q, R), np.int8)
    best = -(1 << 40)
    bi, bj = 0, 0
    n_end = 0
    n_zero_dir = 0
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
            if mv < 0 or (zero_wins and mv <= 0):
                mv = 0
                p = 0
                n_end += 1
            elif mv == 0:
                n_zero_dir += 1
            H[i + 1, j + 1] = mv
            P[i, j] = p
            # max-cell tie-break of DP-HLS: min (i % pe, i // pe, j)
            if mv > best:
                best = mv; bi = i; bj = j
            elif mv == best:
                if (i % pe < bi % pe) or (i % pe == bi % pe and (i // pe < bi // pe or (i // pe == bi // pe and j < bj))):
                    bi = i; bj = j
    i, j = bi, bj
    k = 0
    term_end = 0
    while True:
        nav = P[i, j]
        out[k] = nav
        k += 1
        if nav == 0:
            term_end = 1
            break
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
    return best, bi, bj, k, n_end, n_zero_dir, term_end


def align(q, r, pe, match=2, mismatch=-3, gap=-1, tie="dphls", int_bits=12):
    qa = np.array([ENC[c] for c in q], np.int8)
    ra = np.array([ENC[c] for c in r], np.int8)
    out = np.zeros(len(q) + len(r) + 2, np.int8)
    s, bi, bj, k, ne, nz, te = sw_core(qa, ra, pe, match, mismatch, gap, tie == "zero", int_bits, out)
    stream = "".join(str(int(v)) for v in out[:k])
    stream = stream[: stream.index("0") + 1]  # kernel prints up to the first 0
    return s, bi, bj, stream, ne, nz, te


def _worker(args):
    lines, pe, match, mismatch, gap, tie, int_bits, base = args
    res = []
    for n, (q, r) in enumerate(lines):
        s, bi, bj, st, ne, nz, te = align(q, r, pe, match, mismatch, gap, tie, int_bits)
        res.append((base + n, s, bi, bj, st, ne, nz, len(q) * len(r), te))
    return res


def run_oracle(pairs, pe, match, mismatch, gap, tie, int_bits, jobs=None):
    import multiprocessing as mp
    jobs = jobs or min(len(os.sched_getaffinity(0)), 16)
    per = max(1, -(-len(pairs) // (jobs * 4)))
    tasks = [(pairs[i:i + per], pe, match, mismatch, gap, tie, int_bits, i) for i in range(0, len(pairs), per)]
    align("A", "A", pe)  # compile once before forking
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


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    g = sub.add_parser("gen")
    g.add_argument("--kind", default="sw"); g.add_argument("--n", type=int, default=1000)
    g.add_argument("--maxlen", type=int, default=256); g.add_argument("--seed", type=int, default=1)
    g.add_argument("-o", required=True)
    o = sub.add_parser("oracle")
    o.add_argument("pairs"); o.add_argument("-o", required=True); o.add_argument("--pe", type=int, required=True)
    o.add_argument("--tie", choices=["dphls", "zero"], default="dphls")
    o.add_argument("--match", type=int, default=2); o.add_argument("--mismatch", type=int, default=-3)
    o.add_argument("--gap", type=int, default=-1); o.add_argument("--int-bits", type=int, default=12)
    o.add_argument("--stats", help="write per-pair coverage stats (END cells, 0-score direction cells) here")
    c = sub.add_parser("compare")
    c.add_argument("a"); c.add_argument("b"); c.add_argument("--ignore-score", action="store_true")
    a = ap.parse_args()
    if a.cmd == "gen":
        write_pairs(generate(a.kind, a.n, a.maxlen, a.seed), a.o)
    elif a.cmd == "oracle":
        pairs = read_pairs(a.pairs)
        res = run_oracle(pairs, a.pe, a.match, a.mismatch, a.gap, a.tie, a.int_bits)
        with open(a.o, "w") as f:
            for (i, s, bi, bj, st, *_r) in res:
                f.write(f"{i} {s} {bi} {bj} 0 {st}\n")
        ne = sum(x[5] for x in res); nz = sum(x[6] for x in res); cells = sum(x[7] for x in res)
        ends_at_end = sum(x[8] for x in res)
        summ = (f"pairs={len(res)} cells={cells} END_cells={ne} ({100.0 * ne / max(cells, 1):.1f}%) "
                f"zero_score_direction_cells={nz} paths_ending_on_END={ends_at_end} "
                f"paths_ending_on_boundary={len(res) - ends_at_end} multi_chunk_pairs={sum(1 for p in pairs if len(p[0]) > a.pe)}")
        print(summ)
        if a.stats:
            with open(a.stats, "w") as f:
                f.write(summ + "\n")
    elif a.cmd == "compare":
        sys.exit(1 if compare(a.a, a.b, a.ignore_score) else 0)


if __name__ == "__main__":
    main()

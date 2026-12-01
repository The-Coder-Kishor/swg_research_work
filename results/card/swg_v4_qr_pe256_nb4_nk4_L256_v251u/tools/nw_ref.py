#!/usr/bin/env python3
"""Seeded dataset generator + software oracle wrapper for DP-HLS Kernel #1 (Global Linear).

The oracle core is tools/nw_ref.cpp (bit-exact with the kernel's traceback stream; see its header).
This module:
  * generates datasets from a seed (never stored; regenerate instead):
      - 'mix'    : 50% PBSIM2-like noisy pairs (30% error, CLR-ish sub/ins/del mix) truncated to maxlen,
                   40% independent random pairs with random lengths, 10% edge cases
      - 'full'   : random pairs at exactly maxlen x maxlen (throughput runs, worst-case cells)
      - 'edge'   : deterministic edge cases (all-match, all-mismatch, gap-only, length 1, max length, ...)
  * runs the C++ oracle and parses its output
  * compares kernel output files against the oracle.

CLI:
  nw_ref.py gen   --kind mix --n 10000 --maxlen 256 --seed 1 -o pairs.txt
  nw_ref.py oracle pairs.txt -o oracle.txt [--match 2 --mismatch -3 --gap -1 --int-bits 12]
  nw_ref.py compare oracle.txt kernel.txt         # kernel.txt in the same line format (score field ignored)
  nw_ref.py selftest                              # pure-python vs C++ oracle on small random pairs
"""
import argparse
import os
import random
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ORACLE_SRC = os.path.join(HERE, "nw_ref.cpp")
ORACLE_BIN = os.path.join(HERE, "nw_ref_bin")
ALPHA = "ACGT"

DEFAULT_SCORING = dict(match=2, mismatch=-3, gap=-1, int_bits=12)  # DP-HLS host scoring; ap_fixed<16,12>


# ----------------------------------------------------------------------------- datasets
def _rand_seq(rng, n):
    return "".join(rng.choice(ALPHA) for _ in range(n))


def _pbsim_like(rng, ref, err=0.30, ratio=(6, 50, 54)):
    """Noisy copy of ref with total error rate err split sub:ins:del = ratio (PBSIM2 CLR default)."""
    s, i, d = ratio
    tot = s + i + d
    p_sub, p_ins, p_del = err * s / tot, err * i / tot, err * d / tot
    out = []
    for c in ref:
        x = rng.random()
        if x < p_sub:
            out.append(rng.choice([a for a in ALPHA if a != c]))
        elif x < p_sub + p_ins:
            out.append(rng.choice(ALPHA))
            out.append(c)
        elif x < p_sub + p_ins + p_del:
            continue
        else:
            out.append(c)
    return "".join(out)


def edge_cases(maxlen):
    m = maxlen
    E = []
    E.append(("A" * m, "A" * m))                      # all-match, max length
    E.append(("ACGT" * (m // 4), "ACGT" * (m // 4)))  # all-match, varied
    E.append(("A" * m, "C" * m))                      # all-mismatch
    E.append(("ACGT" * (m // 4), "CATG" * (m // 4)))  # all-mismatch, varied
    E.append(("A", "A"))                              # length 1 match
    E.append(("A", "C"))                              # length 1 mismatch
    E.append(("G", "ACGT" * (m // 4)))                # gap-only (query 1)
    E.append(("ACGT" * (m // 4), "T"))                # gap-only (reference 1)
    E.append(("A", "C" * m))                          # 1 vs max, no match at all
    E.append(("C" * m, "A"))
    E.append(("A" * (m // 2), "A" * m))               # half length, all gaps on one side
    E.append(("A" * m, "A" * (m // 2)))
    E.append(("AC", "CA"))                            # tie-heavy tiny cases
    E.append(("AAAA", "AA"))
    E.append(("AT" * (m // 2), "TA" * (m // 2)))      # tie-heavy at max length
    return E


def generate(kind, n, maxlen, seed):
    rng = random.Random(seed)
    pairs = []
    if kind == "edge":
        return edge_cases(maxlen)
    if kind == "full":
        for _ in range(n):
            pairs.append((_rand_seq(rng, maxlen), _rand_seq(rng, maxlen)))
        return pairs
    if kind == "pbsim":
        while len(pairs) < n:
            ref = _rand_seq(rng, maxlen)
            q = _pbsim_like(rng, ref)[:maxlen]
            if q:
                pairs.append((q, ref))
        return pairs
    if kind == "mix":
        E = edge_cases(maxlen)
        n_edge = max(len(E), n // 10)
        n_pb = n // 2
        n_rand = n - n_edge - n_pb
        pairs += generate("pbsim", n_pb, maxlen, seed * 7 + 1)
        for _ in range(n_rand):
            pairs.append((_rand_seq(rng, rng.randint(1, maxlen)), _rand_seq(rng, rng.randint(1, maxlen))))
        while len(pairs) < n:
            pairs.extend(E)
        pairs = pairs[:n] if len(pairs) > n else pairs
        rng.shuffle(pairs)
        # guarantee every edge case is present at least once
        missing = [e for e in E if e not in set(pairs)]
        pairs[: len(missing)] = missing
        return pairs
    raise ValueError(kind)


def write_pairs(pairs, path):
    with open(path, "w") as f:
        for q, r in pairs:
            f.write(f"{q} {r}\n")


def read_pairs(path):
    with open(path) as f:
        return [tuple(l.split()) for l in f if l.strip()]


# ----------------------------------------------------------------------------- oracle
def build_oracle():
    if not os.path.exists(ORACLE_BIN) or os.path.getmtime(ORACLE_BIN) < os.path.getmtime(ORACLE_SRC):
        subprocess.check_call(["g++", "-O2", "-std=c++14", "-o", ORACLE_BIN, ORACLE_SRC])
    return ORACLE_BIN


def run_oracle(pairs_path, out_path, match, mismatch, gap, int_bits, jobs=None):
    """Run the C++ oracle, split over `jobs` processes (ids renumbered to the global line index)."""
    exe = build_oracle()
    hdr = f"{match} {mismatch} {gap} {int_bits}\n"
    with open(pairs_path) as fi:
        lines = [l for l in fi if l.strip()]
    jobs = jobs or min(len(os.sched_getaffinity(0)), 16)
    per = max(1, -(-len(lines) // jobs))
    chunks = [lines[i:i + per] for i in range(0, len(lines), per)] or [[]]
    import tempfile
    with tempfile.TemporaryDirectory() as td:
        procs = []
        for k, ch in enumerate(chunks):  # file-backed stdin/stdout: no pipe deadlock on large outputs
            fin, fout = os.path.join(td, f"in{k}"), os.path.join(td, f"out{k}")
            with open(fin, "w") as f:
                f.write(hdr + "".join(ch))
            procs.append((subprocess.Popen([exe], stdin=open(fin), stdout=open(fout, "w")), fout, len(ch)))
        with open(out_path, "w") as fo:
            base = 0
            for pr, fout, n in procs:
                if pr.wait() != 0:
                    raise subprocess.CalledProcessError(pr.returncode, exe)
                with open(fout) as f:
                    for l in f:
                        i, rest = l.split(" ", 1)
                        fo.write(f"{int(i) + base} {rest}")
                base += n
    return out_path


def parse_results(path):
    res = {}
    with open(path) as f:
        for l in f:
            t = l.split()
            if not t:
                continue
            res[int(t[0])] = dict(score=int(t[1]), tb_i=int(t[2]), tb_j=int(t[3]), wrapped=int(t[4]), stream=t[5])
    return res


def compare(oracle_path, kernel_path, max_report=10):
    o, k = parse_results(oracle_path), parse_results(kernel_path)
    bad, wrapped = [], 0
    for i, ov in o.items():
        wrapped += ov["wrapped"]
        kv = k.get(i)
        if kv is None or (kv["tb_i"], kv["tb_j"], kv["stream"]) != (ov["tb_i"], ov["tb_j"], ov["stream"]):
            bad.append(i)
    print(f"pairs={len(o)} kernel_lines={len(k)} mismatches={len(bad)} oracle_wrapped={wrapped}")
    for i in bad[:max_report]:
        print(f"  MISMATCH id={i}\n    oracle: {o[i]}\n    kernel: {k.get(i)}")
    return len(bad), wrapped


# ----------------------------------------------------------------------------- pure python (selftest)
def py_oracle(q, r, match, mismatch, gap, int_bits):
    span, half = 1 << int_bits, 1 << (int_bits - 1)
    wrap = lambda v: ((v + half) % span) - half
    Q, R = len(q), len(r)
    H = [[0] * (R + 1) for _ in range(Q + 1)]
    P = [[0] * R for _ in range(Q)]
    for j in range(R):
        H[0][j + 1] = wrap(H[0][j] + gap)
    for i in range(Q):
        H[i + 1][0] = wrap(H[i][0] + gap)
        for j in range(R):
            ins = wrap(H[i + 1][j] + gap)
            dele = wrap(H[i][j + 1] + gap)
            mm = wrap(H[i][j] + (match if q[i] == r[j] else mismatch))
            mx, p = ins, 1
            if mx < mm:
                mx, p = mm, 2
            if mx < dele:
                mx, p = dele, 3
            H[i + 1][j + 1], P[i][j] = mx, p
    s, vr, vc = "", Q - 1, R - 1
    while True:
        nav = P[vr][vc]
        s += str(nav)
        if vr <= 0 or vc <= 0:
            break
        if nav == 1:
            vc -= 1
        elif nav == 3:
            vr -= 1
        else:
            vr -= 1
            vc -= 1
    return H[Q][R], s + "0"


def selftest():
    import tempfile
    pairs = generate("mix", 300, 40, 123) + edge_cases(40)
    sc = DEFAULT_SCORING
    with tempfile.TemporaryDirectory() as d:
        pp, op = os.path.join(d, "p.txt"), os.path.join(d, "o.txt")
        write_pairs(pairs, pp)
        run_oracle(pp, op, sc["match"], sc["mismatch"], sc["gap"], sc["int_bits"])
        res = parse_results(op)
    bad = 0
    for i, (q, r) in enumerate(pairs):
        sc_py, st_py = py_oracle(q, r, sc["match"], sc["mismatch"], sc["gap"], sc["int_bits"])
        if (sc_py, st_py) != (res[i]["score"], res[i]["stream"]):
            bad += 1
    print(f"selftest: {len(pairs)} pairs, {bad} disagreements between python and C++ oracle")
    return bad == 0


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd")
    g = sub.add_parser("gen")
    g.add_argument("--kind", default="mix", choices=["mix", "full", "pbsim", "edge"])
    g.add_argument("--n", type=int, default=10000)
    g.add_argument("--maxlen", type=int, default=256)
    g.add_argument("--seed", type=int, default=1)
    g.add_argument("-o", required=True)
    o = sub.add_parser("oracle")
    o.add_argument("pairs")
    o.add_argument("-o", required=True)
    for k, v in DEFAULT_SCORING.items():
        o.add_argument("--" + k.replace("_", "-"), type=int, default=v)
    c = sub.add_parser("compare")
    c.add_argument("oracle")
    c.add_argument("kernel")
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "gen":
        write_pairs(generate(a.kind, a.n, a.maxlen, a.seed), a.o)
    elif a.cmd == "oracle":
        run_oracle(a.pairs, a.o, a.match, a.mismatch, a.gap, a.int_bits)
    elif a.cmd == "compare":
        nbad, _ = compare(a.oracle, a.kernel)
        sys.exit(1 if nbad else 0)
    elif a.cmd == "selftest":
        sys.exit(0 if selftest() else 1)


if __name__ == "__main__":
    main()

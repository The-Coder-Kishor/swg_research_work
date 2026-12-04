#!/usr/bin/env python3
"""E5: GACT-style tiling of long read pairs (~10 kb) through the DP-HLS Global Linear kernel.

Tiling convention (see notes/e5/RESULTS.md for the full rationale)
------------------------------------------------------------------
DP-HLS ships no host-side tiling for Global Linear (third_party/DP-HLS has only a stale `sw_tiling` config for
LocalLinear whose host/testbench files are not in the tree), so we follow GACT (Turakhia et al., ASPLOS'18, Alg. 1):

* Tiles are processed from the END of the pair toward the start. With the current anchor (i, j) (number of query /
  reference bases not yet aligned), the tile is  q[i-h : i] x r[j-w : j],  h = min(T, i), w = min(T, j).
* The kernel computes a global (NW) alignment of the tile and traces back from the tile's bottom-right cell
  (= the anchor). This is exactly GACT's "traceback from the tile corner" for every non-first tile; the kernel's
  forced-global start corner plays the role of GACT's unconstrained top-left (GACT tiles are SW-style; ours are NW,
  which is what the kernel computes -- a quality caveat, not an exactness one).
* Only the traceback prefix up to the overlap boundary is committed: we walk the traceback from the anchor and stop
  at the first cell where the tile-local consumed counts reach  i_off >= T-O  or  j_off >= T-O.  The anchor moves
  to (i - i_off, j - j_off).  A tile is TERMINAL when it reaches both sequence starts (i <= T and j <= T); its
  whole path is committed. Tiles per read ~= (N - O) / (T - O) for a diagonal path.
* If a tile path exhausts one sequence (reaches its global start), the remainder of the other is gaps and the
  read is done.
* Kernel stream semantics (tools/nw_ref.cpp): the stream emits the nav at each cell starting at (h-1, w-1) and stops
  right after emitting the nav of the first cell with row<=0 or col<=0, without moving. We apply that last move;
  if we land on row/col -1 the rest is pure gaps along the boundary; if we land on row 0 / col 0 (LEFT on row 0 or
  UP on col 0) we continue along that row/column with pointers recomputed exactly (same candidates, wrap and tie
  order as the kernel: LEFT, then DIAG if strictly greater, then UP if strictly greater). This only ever matters
  in tiles that touch a sequence start, because the committed prefix of a non-terminal tile stops at T-O.

Within a read tiles are sequential; across reads they are independent, so each ROUND sends the next tile of every
unfinished read as one batch through the backend.

Backends: oracle (tools/nw_ref.cpp via nw_ref.run_oracle), csim (DP-HLS C-sim testbench compiled with a build's
exact DEFS), hw (host/bin/host_gl_nb<NB>_L<L>[_lt] on node08 -- card runs only).

CLI:
  tile_driver.py gen --n 24 --len 10000 --err 0.05,0.10,0.15 --ratio 1:1:1 --seed 5 -o pairs.txt
  tile_driver.py run --pairs P --T 256 --O 128 --backend oracle --workdir W --summary S.json
  tile_driver.py run --pairs P --T 256 --O 128 --backend csim --build gl_r3_pe64_nb8_nk4_L256 --check oracle ...
  tile_driver.py run ... --backend hw --build gl_r3_pe64_nb8_nk4_L256 [--hw-cmd TEMPLATE] [--check oracle]
  tile_driver.py predict S1.json S2.json ...     # predicted 10-kb reads/s table from measured tiles/read
  tile_driver.py selftest
"""
import argparse
import hashlib
import json
import os
import random
import re
import shlex
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import nw_ref  # noqa: E402  (oracle, file formats, _pbsim_like)

SC = dict(match=2, mismatch=-3, gap=-1)
VITIS_INC = "/home/Xilinx/2025.1/Vitis/include"

# measured per-tile kernel throughput (REPORT.md §1, full-size tiles, kernel-only aln/s)
MEASURED = [
    # (T, label, aln/s, result file)
    (256, "bin PE64 NB8 NK4 (32 blk)", 940334, "results/gl_bin_pe64_nb8_nk4_L256__full_n100000_s3_tput.json"),
    (256, "r3 PE64 NB8 NK4 (32 blk)", 940450, "results/gl_r3_pe64_nb8_nk4_L256__full_n100000_s3_tput.json"),
    (256, "bin PE64 NB16 NK4 (64 blk)", 1609980, "results/gl_bin_pe64_nb16_nk4_L256__full_n100000_s3_tput.json"),
    (1024, "bin PE128 NB4 NK4 (16 blk)", 147282, "results/gl_bin_pe128_nb4_nk4_L1024__full_n20000_s3_tput.json"),
    (1024, "r3 PE128 NB4 NK4 (16 blk)", 132993, "results/gl_r3_pe128_nb4_nk4_L1024__full_n20000_s3_tput.json"),
    (2048, "bin PE128 NB4 NK3 (12 blk, 432 URAM)", 31749, "results/gl_bin_pe128_nb4_nk3_L2048__full_n20000_s3_tput.json"),
    (2048, "r3 PE128 NB4 NK4 (16 blk, 432 URAM)", 41174, "results/gl_r3_pe128_nb4_nk4_L2048__full_n20000_s3_tput.json"),
]


# ============================================================================ dataset
def gen_long(n, length, errs, ratio, seed, sv_n=0, sv_len=(50, 300)):
    """n pairs (query, reference): reference random `length` bp, query a noisy copy with error rate cycling over
    `errs` and sub:ins:del = ratio (nw_ref._pbsim_like). Optional stress: sv_n long indels per read (length uniform
    in sv_len, insertion or deletion with equal probability) applied to the query before the small errors.
    Returns pairs and per-pair error rates."""
    rng = random.Random(seed)
    pairs, meta = [], []
    for k in range(n):
        e = errs[k % len(errs)]
        ref = "".join(rng.choice("ACGT") for _ in range(length))
        src = ref
        for _ in range(sv_n):
            pos, ln = rng.randrange(len(src)), rng.randint(*sv_len)
            if rng.random() < 0.5:
                src = src[:pos] + "".join(rng.choice("ACGT") for _ in range(ln)) + src[pos:]
            else:
                src = src[:pos] + src[pos + ln:]
        q = nw_ref._pbsim_like(rng, src, err=e, ratio=ratio)
        pairs.append((q, ref))
        meta.append(e)
    return pairs, meta


# ============================================================================ kernel semantics helpers
def _wrap(v, int_bits):
    span, half = 1 << int_bits, 1 << (int_bits - 1)
    return ((v + half) % span) - half


def row0_ptrs(q0, r, gap, match, mismatch, int_bits):
    """ptr[j] for cells (0, j): H[-1][j] = gap*(j+1), H[0][-1] = gap, H[-1][-1] = 0."""
    out, left = [], _wrap(gap, int_bits)
    for j in range(len(r)):
        ins = _wrap(left + gap, int_bits)
        dele = _wrap(gap * (j + 1) + gap, int_bits)
        mm = _wrap((gap * j if j > 0 else 0) + (match if q0 == r[j] else mismatch), int_bits)
        mx, p = ins, 1
        if mx < mm:
            mx, p = mm, 2
        if mx < dele:
            mx, p = dele, 3
        out.append(p)
        left = mx
    return out


def col0_ptrs(q, r0, gap, match, mismatch, int_bits):
    """ptr[i] for cells (i, 0): H[i][-1] = gap*(i+1), H[-1][0] = gap."""
    out, up = [], _wrap(gap, int_bits)
    for i in range(len(q)):
        ins = _wrap(gap * (i + 1) + gap, int_bits)
        dele = _wrap(up + gap, int_bits)
        mm = _wrap((gap * i if i > 0 else 0) + (match if q[i] == r0 else mismatch), int_bits)
        mx, p = ins, 1
        if mx < mm:
            mx, p = mm, 2
        if mx < dele:
            mx, p = dele, 3
        out.append(p)
        up = mx
    return out


def walk_tile(tq, tr, stream, limit, terminal, int_bits, sc=SC):
    """Walk the tile traceback from the anchor (bottom-right). Returns (ops, i_off, j_off, hit_start) with ops in
    traceback order (end -> start) as chars: '=' / 'X' (diag), 'I' (query base, UP), 'D' (reference base, LEFT).
    Stops (non-terminal tiles) at the first cell where i_off >= limit or j_off >= limit. hit_start = the path
    reached row -1 or col -1 of the tile (only possible on an axis whose tile reaches the sequence start)."""
    h, w = len(tq), len(tr)
    vr, vc = h - 1, w - 1
    ops = []
    k = 0
    row0 = col0 = None

    def stop():
        return (not terminal) and ((h - 1 - vr) >= limit or (w - 1 - vc) >= limit)

    def apply(nav):
        nonlocal vr, vc
        if nav == 1:
            ops.append("D"); vc -= 1
        elif nav == 3:
            ops.append("I"); vr -= 1
        elif nav == 2:
            ops.append("=" if tq[vr] == tr[vc] else "X"); vr -= 1; vc -= 1
        else:
            raise ValueError(f"bad nav {nav}")

    # 1) the kernel stream
    while True:
        if stop():
            return ops, h - 1 - vr, w - 1 - vc, False
        nav = int(stream[k]); k += 1
        if nav == 0:
            raise ValueError("stream ended before a boundary cell")
        last_boundary = vr <= 0 or vc <= 0
        apply(nav)
        if last_boundary:
            break
    # 2) completion along row 0 / col 0 (pointers recomputed), then pure gaps along row/col -1
    while vr >= 0 and vc >= 0:
        if stop():
            return ops, h - 1 - vr, w - 1 - vc, False
        if vr == 0:
            row0 = row0 or row0_ptrs(tq[0], tr, sc["gap"], sc["match"], sc["mismatch"], int_bits)
            apply(row0[vc])
        else:  # vc == 0
            col0 = col0 or col0_ptrs(tq, tr[0], sc["gap"], sc["match"], sc["mismatch"], int_bits)
            apply(col0[vr])
    while vr >= 0 or vc >= 0:
        if stop():
            return ops, h - 1 - vr, w - 1 - vc, False
        if vr >= 0:
            ops.append("I"); vr -= 1
        else:
            ops.append("D"); vc -= 1
    return ops, h, w, True


def full_traceback_py(q, r, int_bits, sc=SC):
    """Reference for selftest: full matrix, traceback continued to (-1,-1) with the kernel's pointers."""
    Q, R = len(q), len(r)
    g, m, x = sc["gap"], sc["match"], sc["mismatch"]
    H = [[0] * (R + 1) for _ in range(Q + 1)]
    P = [[0] * R for _ in range(Q)]
    for j in range(R):
        H[0][j + 1] = _wrap(H[0][j] + g, int_bits)
    for i in range(Q):
        H[i + 1][0] = _wrap(H[i][0] + g, int_bits)
        for j in range(R):
            ins = _wrap(H[i + 1][j] + g, int_bits)
            dele = _wrap(H[i][j + 1] + g, int_bits)
            mm = _wrap(H[i][j] + (m if q[i] == r[j] else x), int_bits)
            mx, p = ins, 1
            if mx < mm:
                mx, p = mm, 2
            if mx < dele:
                mx, p = dele, 3
            H[i + 1][j + 1], P[i][j] = mx, p
    ops, vr, vc = [], Q - 1, R - 1
    while vr >= 0 and vc >= 0:
        p = P[vr][vc]
        if p == 1:
            ops.append("D"); vc -= 1
        elif p == 3:
            ops.append("I"); vr -= 1
        else:
            ops.append("=" if q[vr] == r[vc] else "X"); vr -= 1; vc -= 1
    ops += ["I"] * (vr + 1) + ["D"] * (vc + 1)
    return H[Q][R], ops


def score_ops(ops, sc=SC):
    return sum(sc["match"] if o == "=" else sc["mismatch"] if o == "X" else sc["gap"] for o in ops)


def cigar(ops_fwd):
    out, prev, n = [], None, 0
    for o in ops_fwd:
        if o == prev:
            n += 1
        else:
            if prev:
                out.append(f"{n}{prev}")
            prev, n = o, 1
    if prev:
        out.append(f"{n}{prev}")
    return "".join(out)


# ============================================================================ backends
def _write_tiles(tiles, path):
    with open(path, "w") as f:
        for q, r in tiles:
            f.write(f"{q} {r}\n")


def _parse_lines(path, n):
    res = nw_ref.parse_results(path)
    if len(res) != n or sorted(res) != list(range(n)):
        raise RuntimeError(f"{path}: expected {n} result lines with ids 0..{n-1}, got {len(res)}")
    return [res[i] for i in range(n)]


class OracleBackend:
    name = "oracle"

    def __init__(self, int_bits, workdir, jobs=None):
        self.int_bits, self.wd, self.jobs = int_bits, workdir, jobs

    def align(self, tiles, tag):
        p, o = os.path.join(self.wd, f"{tag}.oracle.pairs"), os.path.join(self.wd, f"{tag}.oracle.out")
        _write_tiles(tiles, p)
        nw_ref.run_oracle(p, o, SC["match"], SC["mismatch"], SC["gap"], self.int_bits, jobs=self.jobs)
        res = _parse_lines(o, len(tiles))
        os.remove(p); os.remove(o)
        return res, {}


def build_params(build):
    bp = os.path.join(REPO, "builds", build, "build_params.txt")
    txt = open(bp).read()
    defs = txt.split("DEFS=", 1)[1].split("\n")[0].split()
    get = lambda k: int(re.search(rf"-D{k}=(\d+)", " ".join(defs)).group(1))
    m = re.search(r"_nk(\d+)_", build)
    return dict(defs=defs, L=get("MAX_QUERY_LENGTH"), NB=get("N_BLOCKS"), PE=get("PE_NUM"),
                scheme=get("TB_SCHEME"), lt="-DLONG_TILE" in defs, NK=int(m.group(1)) if m else 1)


class CsimBackend:
    """DP-HLS C-sim testbench (dphls/tb/tb_global_linear.cpp) compiled with the build's exact DEFS."""
    name = "csim"

    def __init__(self, build, workdir, jobs=None):
        self.bp = build_params(build)
        self.wd = workdir
        self.jobs = jobs or min(len(os.sched_getaffinity(0)), 16)
        self.exe = os.path.join(workdir, f"tb_{build}")
        if not os.path.exists(self.exe):
            D = os.path.join(REPO, "dphls")
            src = [f"{D}/tb/tb_global_linear.cpp"] + [f"{D}/src/{s}.cpp" for s in
                                                      ("seq_align_multiple", "align", "utils", "traceback", "pe")]
            src.append(f"{D}/kernels/global_linear/kernel_global_linear.cpp")
            cmd = ["g++", "-O2", "-std=c++14", "-w"] + self.bp["defs"] + [
                f"-I{D}/kernels/global_linear", f"-I{D}/include", f"-I{VITIS_INC}"] + src + ["-o", self.exe]
            t = time.time()
            subprocess.check_call(cmd)
            print(f"[csim] built {self.exe} in {time.time()-t:.0f}s: {' '.join(self.bp['defs'])}", flush=True)

    def align(self, tiles, tag):
        L, n = self.bp["L"], len(tiles)
        assert all(0 < len(q) <= L and 0 < len(r) <= L for q, r in tiles), "tile exceeds kernel max length"
        # split over processes (each tb processes its chunk in N_BLOCKS batches, like the kernel)
        per = max(1, -(-n // self.jobs))
        chunks = [list(range(s, min(n, s + per))) for s in range(0, n, per)]
        procs = []
        for c, idx in enumerate(chunks):
            p, o = os.path.join(self.wd, f"{tag}.csim{c}.pairs"), os.path.join(self.wd, f"{tag}.csim{c}.out")
            _write_tiles([tiles[i] for i in idx], p)
            procs.append((subprocess.Popen([self.exe, p, o, str(SC["match"]), str(SC["mismatch"]), str(SC["gap"])],
                                           stdout=subprocess.DEVNULL), p, o, idx))
        res = [None] * n
        for pr, p, o, idx in procs:
            if pr.wait() != 0:
                raise RuntimeError(f"tb failed rc={pr.returncode}")
            for k, v in enumerate(_parse_lines(o, len(idx))):
                res[idx[k]] = v
            os.remove(p); os.remove(o)
        return res, {}


HW_TEMPLATE = ("{repo}/host/bin/host_gl_nb{NB}_L{L}{lt} --xclbin {xclbin} --pairs {pairs} --out {out} "
               "--nk {NK} --inflight 64 --reps {reps} --match {match} --mismatch {mismatch} --gap {gap}")


class HwBackend:
    """Host binary on the U50. Run ONLY on node08 via scripts/run_e5.sh (which holds the card lock)."""
    name = "hw"

    def __init__(self, build, workdir, template=None, reps=1):
        self.bp = build_params(build)
        self.wd = workdir
        xcl = [f for f in os.listdir(os.path.join(REPO, "builds", build))
               if f.endswith(".xclbin") and "link" not in f]
        self.fmt = dict(repo=REPO, NB=self.bp["NB"], L=self.bp["L"], NK=self.bp["NK"], lt="_lt" if self.bp["lt"] else "",
                        xclbin=os.path.join(REPO, "builds", build, sorted(xcl)[0]), reps=reps)
        self.template = template or HW_TEMPLATE

    def command(self, pairs, out):
        return self.template.format(pairs=pairs, out=out, **self.fmt, **SC)

    def align(self, tiles, tag):
        L = self.bp["L"]
        assert all(0 < len(q) <= L and 0 < len(r) <= L for q, r in tiles)
        p, o = os.path.join(self.wd, f"{tag}.hw.pairs"), os.path.join(self.wd, f"{tag}.hw.out")
        _write_tiles(tiles, p)
        cmd = self.command(p, o)
        t = time.time()
        out = subprocess.run(shlex.split(cmd), check=True, stdout=subprocess.PIPE, text=True).stdout
        wall = time.time() - t
        js = json.loads(out[out.index("{"):])
        res = _parse_lines(o, len(tiles))
        os.remove(p); os.remove(o)
        return res, dict(kernel_s=js["kernel_median_s"], e2e_s=js["e2e_median_s"], wall_s=wall, host=js)


# ============================================================================ tiling driver
class ReadState:
    __slots__ = ("q", "r", "i", "j", "ops", "tiles", "done", "dims")

    def __init__(self, q, r):
        self.q, self.r, self.i, self.j, self.ops, self.tiles, self.done = q, r, len(q), len(r), [], 0, False
        self.dims = []  # (h, w) of every tile sent

    def next_tile(self, T):
        h, w = min(T, self.i), min(T, self.j)
        return self.q[self.i - h:self.i], self.r[self.j - w:self.j], (self.i <= T and self.j <= T)

    def commit(self, ops, i_off, j_off, hit_start, dims):
        self.dims.append(dims)
        self.ops += ops
        self.i -= i_off
        self.j -= j_off
        self.tiles += 1
        if self.i == 0 or self.j == 0:  # one sequence exhausted: the rest of the other is gaps (global)
            self.ops += ["I"] * self.i + ["D"] * self.j
            self.i = self.j = 0
            self.done = True


def tile_round(states, T, O, int_bits, results, tiles_meta):
    for st, res, (tq, tr, term) in zip(states, results, tiles_meta):
        if res["tb_i"] != len(tq) - 1 or res["tb_j"] != len(tr) - 1:
            raise RuntimeError(f"tb start {res['tb_i']},{res['tb_j']} != tile corner {len(tq)-1},{len(tr)-1}")
        ops, io, jo, hit = walk_tile(tq, tr, res["stream"], T - O, term, int_bits)
        if io == 0 and jo == 0:
            raise RuntimeError("no progress")
        st.commit(ops, io, jo, hit, (len(tq), len(tr)))


def run_tiling(pairs, T, O, backend, check=None, log=print):
    """Returns per-read results and per-round stats. If `check` is given, every round's identical tile list is
    also sent to the check backend and outputs are compared per tile; the two runs proceed independently
    (each with its own results), so a divergence shows up in both the per-tile and the stitched comparison."""
    assert 0 < O < T
    ib = backend.int_bits if hasattr(backend, "int_bits") else (16 if backend.bp["lt"] else 12)
    runs = {"main": [ReadState(q, r) for q, r in pairs]}
    if check:
        runs["check"] = [ReadState(q, r) for q, r in pairs]
    rounds, tile_mism, tile_cmp = [], 0, 0
    mism_examples = []
    rnd = 0
    while any(not s.done for s in runs["main"]) or (check and any(not s.done for s in runs["check"])):
        info = {"round": rnd}
        outs = {}
        for key, be in (("main", backend), ("check", check)):
            if be is None:
                continue
            act = [s for s in runs[key] if not s.done]
            if not act:
                continue
            meta = [s.next_tile(T) for s in act]
            t = time.time()
            res, tim = be.align([(m[0], m[1]) for m in meta], f"r{rnd}_{key}")
            info[f"{key}_s"] = time.time() - t
            info[f"{key}_tiles"] = len(act)
            info.update({f"{key}_{k}": v for k, v in tim.items() if k != "host"})
            outs[key] = (act, meta, res)
        if check and "main" in outs and "check" in outs:
            mi = {id(s): k for k, s in enumerate(runs["main"])}
            ci = {id(s): k for k, s in enumerate(runs["check"])}
            ma = {mi[id(s)]: (m, r) for s, m, r in zip(*outs["main"])}
            ca = {ci[id(s)]: (m, r) for s, m, r in zip(*outs["check"])}
            for rid in ma.keys() & ca.keys():
                (mm, mr), (cm, cr) = ma[rid], ca[rid]
                if mm[:2] != cm[:2]:
                    continue  # runs already diverged for this read: inputs differ
                tile_cmp += 1
                if (mr["tb_i"], mr["tb_j"], mr["stream"]) != (cr["tb_i"], cr["tb_j"], cr["stream"]):
                    tile_mism += 1
                    if len(mism_examples) < 5:
                        mism_examples.append(dict(round=rnd, read=rid, main=mr, check=cr))
        for key, (act, meta, res) in outs.items():
            tile_round(act, T, O, ib, res, meta)
        rounds.append(info)
        if rnd % 10 == 0 or not any(not s.done for s in runs["main"]):
            log(f"[round {rnd}] " + " ".join(f"{k}={v:.3g}" if isinstance(v, float) else f"{k}={v}"
                                              for k, v in info.items() if k != "round"))
        rnd += 1
    out = {}
    for key, sts in runs.items():
        reads = []
        for (q, r), s in zip(pairs, sts):
            fwd = s.ops[::-1]
            assert sum(o != "D" for o in fwd) == len(q) and sum(o != "I" for o in fwd) == len(r), "ops do not consume pair"
            cg = cigar(fwd)
            reads.append(dict(tiles=s.tiles, dims=s.dims, score=score_ops(fwd), cigar=cg,
                              cigar_md5=hashlib.md5(cg.encode()).hexdigest()))
        out[key] = reads
    return out, rounds, dict(tiles_compared=tile_cmp, tile_mismatches=tile_mism, examples=mism_examples)


def full_nw_scores(pairs, workdir, jobs=None):
    p, o = os.path.join(workdir, "full.pairs"), os.path.join(workdir, "full.out")
    _write_tiles(pairs, p)
    nw_ref.run_oracle(p, o, SC["match"], SC["mismatch"], SC["gap"], 30, jobs=jobs)
    res = nw_ref.parse_results(o)
    assert all(res[i]["wrapped"] == 0 for i in res)
    out = []
    for i, (q, r) in enumerate(pairs):  # full-NW path (kernel tie order), completed to (-1,-1)
        ops, _, _, _ = walk_tile(q, r, res[i]["stream"], 10 ** 9, True, 30)
        assert score_ops(ops) == res[i]["score"]
        out.append((res[i]["score"], hashlib.md5(cigar(ops[::-1]).encode()).hexdigest()))
    return out


def _stats(xs):
    xs = sorted(xs)
    n = len(xs)
    if not n:
        return {}
    q = lambda f: xs[min(n - 1, int(f * n))]
    return dict(n=n, mean=sum(xs) / n, min=xs[0], p50=q(0.5), p90=q(0.9), max=xs[-1])


# ============================================================================ commands
def cmd_run(a):
    SC.update(match=a.match, mismatch=a.mismatch, gap=a.gap)  # every backend, the walker and rescoring use SC
    pairs = nw_ref.read_pairs(a.pairs)
    meta_path = a.pairs + ".meta.json"
    errs = json.load(open(meta_path))["err"] if os.path.exists(meta_path) else [None] * len(pairs)
    if a.limit:
        pairs, errs = pairs[:a.limit], errs[:a.limit]
    os.makedirs(a.workdir, exist_ok=True)

    def mk(name):
        if name == "oracle":
            ib = a.int_bits or (16 if a.T > 256 else 12)
            return OracleBackend(ib, a.workdir, a.jobs)
        if name == "csim":
            return CsimBackend(a.build, a.workdir, a.jobs)
        if name == "hw":
            return HwBackend(a.build, a.workdir, a.hw_cmd, a.hw_reps)
        raise ValueError(name)

    be = mk(a.backend)
    if a.backend != "oracle":
        assert a.T <= be.bp["L"], f"T={a.T} > kernel L={be.bp['L']}"
        if a.T != be.bp["L"]:
            print(f"[warn] T={a.T} < kernel L={be.bp['L']}", flush=True)
    chk = mk(a.check) if a.check else None
    if chk is not None and a.backend != "oracle" and isinstance(chk, OracleBackend):
        chk.int_bits = 16 if be.bp["lt"] else 12  # same score width as the kernel under test
    if isinstance(be, OracleBackend) and chk is not None and hasattr(chk, "bp"):
        be.int_bits = 16 if chk.bp["lt"] else 12
    t0 = time.time()
    out, rounds, tcmp = run_tiling(pairs, a.T, a.O, be, chk, log=lambda s: print(s, flush=True))
    t_tiling = time.time() - t0
    summary = dict(pairs=a.pairs, n_reads=len(pairs), T=a.T, O=a.O, scoring=dict(SC), backend=a.backend, check=a.check, build=a.build,
                   rounds=len(rounds), tiles_total=sum(r["tiles"] for r in out["main"]), tiling_wall_s=t_tiling)
    tiles = [r["tiles"] for r in out["main"]]
    summary["tiles_per_read"] = _stats(tiles)
    # kernel-cost-weighted tiles/read: the DP-HLS wavefront loop runs ceil(h/PE)*(w+PE-1) cycles for an h x w tile
    # (align.cpp), so partial tiles are cheaper; fixed per-call costs (I/O, control) are not. Count-based tiles/read
    # is the conservative bound, this one the optimistic bound.
    wf = lambda h, w, pe: -(-h // pe) * (w + pe - 1)
    summary["wavefront_equiv_tiles_per_read"] = {
        f"PE{pe}": sum(wf(h, w, pe) for r in out["main"] for h, w in r["dims"]) / wf(a.T, a.T, pe) / len(pairs)
        for pe in (64, 128) if a.T % pe == 0}
    if chk is not None:
        sm = sum(1 for x, y in zip(out["main"], out["check"]) if (x["cigar"], x["score"]) != (y["cigar"], y["score"]))
        summary.update(tile_compare=tcmp, stitched_mismatches=sm)
    if a.full_nw:
        fullp = full_nw_scores(pairs, a.workdir, a.jobs)
        full = [x[0] for x in fullp]
        summary["same_path_as_full_nw_frac"] = sum(x[1] == r["cigar_md5"] for x, r in zip(fullp, out["main"])) / len(pairs)
        gaps = [f - r["score"] for f, r in zip(full, out["main"])]
        assert min(gaps) >= 0, "stitched score above the optimum: bug"
        summary["score_gap"] = _stats(gaps)
        summary["score_gap_rel_pct"] = _stats([100.0 * g / abs(f) if f else 0.0 for g, f in zip(gaps, full)])
        summary["exact_optimum_frac"] = sum(g == 0 for g in gaps) / len(gaps)
        by_err = {}
        for e, g, f in zip(errs, gaps, full):
            by_err.setdefault(str(e), []).append(g)
        summary["score_gap_by_err"] = {k: _stats(v) for k, v in sorted(by_err.items())}
        for r, f in zip(out["main"], full):
            r["full_nw"] = f
    if a.backend == "hw":
        ks = sum(r.get("main_kernel_s", 0) for r in rounds)
        es = sum(r.get("main_e2e_s", 0) for r in rounds)
        summary.update(hw_kernel_s=ks, hw_e2e_s=es, hw_reads_per_s_kernel=len(pairs) / ks if ks else None,
                       hw_reads_per_s_e2e=len(pairs) / es if es else None,
                       hw_tiles_per_s_kernel=summary["tiles_total"] / ks if ks else None)
    summary["round_sizes"] = [r.get("main_tiles", 0) for r in rounds]
    with open(a.summary, "w") as f:
        json.dump(summary, f, indent=1)
    if a.per_read:
        with open(a.per_read, "w") as f:
            f.write("id\terr\tqlen\trlen\ttiles\tstitched\tfull_nw\tcigar_md5\n")
            for k, ((q, r), rr) in enumerate(zip(pairs, out["main"])):
                f.write(f"{k}\t{errs[k]}\t{len(q)}\t{len(r)}\t{rr['tiles']}\t{rr['score']}\t{rr.get('full_nw','')}\t{rr['cigar_md5']}\n")
    if a.rounds_out:
        with open(a.rounds_out, "w") as f:
            json.dump(rounds, f)
    print(json.dumps({k: v for k, v in summary.items() if k != "round_sizes"}, indent=1))
    if chk is not None and (tcmp["tile_mismatches"] or summary["stitched_mismatches"]):
        sys.exit(1)


def cmd_predict(a):
    """reads/s = measured full-tile kernel aln/s / tiles per read. Two bounds: count-based (every tile costs a full
    T x T tile; conservative) and wavefront-weighted (partial tiles cost ceil(h/PE)*(w+PE-1); optimistic)."""
    tpr = {}
    for p in a.summaries:
        s = json.load(open(p))
        tpr[(s["T"], s["O"])] = (s["tiles_per_read"]["mean"], s.get("wavefront_equiv_tiles_per_read", {}))
    rows = ["| T, O | design (measured kernel aln/s, REPORT §1) | tiles/s | tiles/read | equiv. full tiles/read "
            "| predicted 10-kb reads/s (conservative .. optimistic) |",
            "|---|---|---|---|---|---|"]
    for key in sorted(tpr):
        T, O = key
        for TT, lab, aps, src in MEASURED:
            if TT != T:
                continue
            pe = 64 if "PE64" in lab else 128
            t, eq = tpr[key]
            e = eq.get(f"PE{pe}", t)
            rows.append(f"| {T}, {O} | [{lab}]({src}) | {aps:,} | {t:.2f} | {e:.2f} | "
                        f"{aps / t:,.0f} .. {aps / e:,.0f} |")
    print("\n".join(rows))


def cmd_gen(a):
    errs = [float(x) for x in a.err.split(",")]
    ratio = tuple(int(x) for x in a.ratio.split(":"))
    sv_len = tuple(int(x) for x in a.sv_len.split(":"))
    pairs, meta = gen_long(a.n, a.len, errs, ratio, a.seed, a.sv_n, sv_len)
    nw_ref.write_pairs(pairs, a.o)
    json.dump(dict(err=meta, ratio=ratio, len=a.len, seed=a.seed, sv_n=a.sv_n, sv_len=sv_len),
              open(a.o + ".meta.json", "w"))
    print(f"wrote {len(pairs)} pairs to {a.o}; qlen {min(len(q) for q,_ in pairs)}..{max(len(q) for q,_ in pairs)}")


def selftest():
    rng = random.Random(7)
    bad = 0
    # (1) stream parse + completion == full python traceback (single terminal tile), incl. tie-heavy and skewed
    cases = [(nw_ref._rand_seq(rng, rng.randint(1, 30)), nw_ref._rand_seq(rng, rng.randint(1, 30))) for _ in range(400)]
    cases += nw_ref.edge_cases(24)
    cases += [("A", "CCCACC"), ("CCACCC", "A"), ("AAAAAAAAG", "G"), ("G", "TTTTTTTG")]
    with tempfile.TemporaryDirectory() as d:
        ob = OracleBackend(12, d, 2)
        res, _ = ob.align(cases, "st")
        for (q, r), rr in zip(cases, res):
            s_ref, ops_ref = full_traceback_py(q, r, 12)
            ops, io, jo, hit = walk_tile(q, r, rr["stream"], 10 ** 9, True, 12)
            if ops != ops_ref or (io, jo) != (len(q), len(r)) or score_ops(ops) != s_ref:
                bad += 1
                if bad < 5:
                    print("walk mismatch", q, r, "".join(ops), "".join(ops_ref))
        print(f"selftest walk: {len(cases)} pairs, {bad} mismatches")
        # (2) tiling invariants on noisy 1-kb pairs: stitched <= full NW, T >= len reproduces full NW exactly
        pairs, _ = gen_long(12, 1000, [0.05, 0.15, 0.30], (1, 1, 1), 3)
        full = [x[0] for x in full_nw_scores(pairs, d, 2)]
        out, rounds, _ = run_tiling(pairs, 4096, 128, OracleBackend(16, d, 2), log=lambda s: None)
        b2 = sum(r["score"] != f for r, f in zip(out["main"], full))
        print(f"selftest single-tile == full NW: {b2} mismatches / {len(pairs)}")
        out, rounds, _ = run_tiling(pairs, 256, 128, OracleBackend(12, d, 2), check=OracleBackend(12, d, 2),
                                    log=lambda s: None)
        b3 = sum(r["score"] > f for r, f in zip(out["main"], full))
        same = all(x == y for x, y in zip(out["main"], out["check"]))
        gaps = [f - r["score"] for f, r in zip(full, out["main"])]
        print(f"selftest T256/O128: rounds={len(rounds)} tiles/read={[r['tiles'] for r in out['main']]} "
              f"score>opt={b3} gaps={gaps} oracle-vs-oracle identical={same}")
    return bad == 0 and b2 == 0 and b3 == 0 and same


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd")
    g = sub.add_parser("gen")
    g.add_argument("--n", type=int, default=24)
    g.add_argument("--len", type=int, default=10000)
    g.add_argument("--err", default="0.05,0.10,0.15")
    g.add_argument("--ratio", default="1:1:1", help="sub:ins:del (PBSIM2 CLR default is 6:50:54)")
    g.add_argument("--seed", type=int, default=5)
    g.add_argument("--sv-n", type=int, default=0, help="long indels per read (stress test)")
    g.add_argument("--sv-len", default="50:300", help="long indel length range lo:hi")
    g.add_argument("-o", required=True)
    r = sub.add_parser("run")
    r.add_argument("--pairs", required=True)
    r.add_argument("--T", type=int, default=256)
    r.add_argument("--O", type=int, default=128)
    r.add_argument("--backend", choices=["oracle", "csim", "hw"], default="oracle")
    r.add_argument("--check", choices=["oracle", "csim"], default=None)
    r.add_argument("--build", default=None, help="builds/<name> (csim: DEFS; hw: host/xclbin/NB/NK)")
    r.add_argument("--hw-cmd", default=None, help=f"hw command template, default: {HW_TEMPLATE}")
    r.add_argument("--hw-reps", type=int, default=1)
    r.add_argument("--int-bits", type=int, default=None)
    r.add_argument("--match", type=int, default=2)
    r.add_argument("--mismatch", type=int, default=-3)
    r.add_argument("--gap", type=int, default=-1)
    r.add_argument("--jobs", type=int, default=None)
    r.add_argument("--limit", type=int, default=0)
    r.add_argument("--full-nw", action="store_true", help="also compute full-matrix NW score per read")
    r.add_argument("--workdir", required=True)
    r.add_argument("--summary", required=True)
    r.add_argument("--per-read", default=None)
    r.add_argument("--rounds-out", default=None)
    p = sub.add_parser("predict")
    p.add_argument("summaries", nargs="+")
    sub.add_parser("selftest")
    a = ap.parse_args()
    if a.cmd == "gen":
        cmd_gen(a)
    elif a.cmd == "run":
        cmd_run(a)
    elif a.cmd == "predict":
        cmd_predict(a)
    elif a.cmd == "selftest":
        sys.exit(0 if selftest() else 1)
    else:
        ap.print_help()


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Model of IDEAS.md #6: take the traceback (TB) recurrence off the critical path at L2048 PE128.

Everything below is measured; each input names its source. Nothing is fitted.

Part A  critical-path decomposition (path 0 of builds/<b>/impl/prescale_worst_setup.rpt, Vivado routed,
        constraint 3.333 ns; Fmax = 1 / (3.333 - WNS)).
Part B  per-alignment cycle budget at L2048 PE128 (results/summary.csv, HLS csynth.rpt, oracle path lengths).
Part C  variants: private TB loop at II=L, shared C-slow engine over K blocks (with/without fill/TB overlap),
        speculative read-ahead; cycles, break-even clocks, projected aln/s.

Usage: tb_engine_model.py [--root DIR] [--no-paths]
"""
import argparse
import csv
import math
import os
import re
import statistics

# ---------------------------------------------------------------- inputs (sources in comments)
L, PE = 2048, 128
WF = (L // PE) * (L + PE - 1)          # 34,800 wavefront cycles = TBMEM_SIZE (DESIGN.md; summary.csv hls_tb_words)
URAM_SITES = 544                       # user-region URAM incl. 4 platform (impl/kernel_hier_util_routed.rpt top row)
URAM_PER_BLOCK = {"bin": 36, "r3": 27}  # results/mem_check.json, REPORT §3
# HLS csynth latencies, builds/gl_r3_pe128_nb1_nk1_L2048/hls/csynth.rpt (identical for bin):
HLS = {
    "CopyQuerys+CopyReferences": 2 * 2051,
    "init loops VITIS_LOOP_137_1/_11 (2x2050; run concurrently, see residual)": 2050,
    "per-chunk loops 83_1 + 117_1 (16 x (130+130))": 16 * 260,
    "WriteTBP": 4099,
    "InitializeMaxScores + ReductionMax": 64 + 130,
}
TB_ITER_LAT = 2   # TracebackLoop iteration latency, II=1 (csynth.rpt; summary.csv ii_traceback=1)

# measured operating points (summary.csv / REPORT §1, §3; aln/s kernel, MHz, blocks)
MEAS = {
    "bin 12 blk (NB4NK3) @142": ("bin", 12, 142, 31749.1),
    "r3 16 blk (NB4NK4) @135": ("r3", 16, 135, 41174.0),
    "r3 20 blk (NB4NK5) @95": ("r3", 20, 95, 29401.7),
    "r3 20 blk _spec @97": ("r3", 20, 97, 29965.3),
}

BUILDS = [  # (build, label)
    ("gl_bin_pe128_nb1_nk1_L2048", "bin NB1"),
    ("gl_r3_pe128_nb1_nk1_L2048", "r3 NB1"),
    ("gl_perpe_pe128_nb1_nk1_L2048", "perpe NB1"),
    ("gl_bin_pe256_nb1_nk1_L2048", "bin PE256 NB1"),
    ("gl_r3_pe256_nb1_nk1_L2048", "r3 PE256 NB1"),
    ("gl_bin_pe128_nb4_nk3_L2048", "bin 12 blk 432U"),
    ("gl_r3_pe128_nb4_nk4_L2048", "r3 16 blk 432U"),
    ("gl_bin_pe128_nb3_nk5_L2048", "bin 15 blk 540U"),
    ("gl_r3_pe128_nb4_nk5_L2048", "r3 20 blk 540U"),
    ("gl_r3_pe128_nb4_nk5_L2048_spec", "r3 20 blk 540U spec"),
    ("gl_bin_pe36_nb1_nk1_L252", "bin PE36"),
    ("gl_r3_pe36_nb1_nk1_L252", "r3 PE36"),
    ("gl_r3_pe36_nb1_nk1_L252_specda", "r3 PE36 specda"),
    ("gl_bin_pe45_nb1_nk1_L270", "bin PE45"),
    ("gl_r3_pe45_nb1_nk1_L270", "r3 PE45"),
    ("gl_r3_pe45_nb1_nk1_L270_specda", "r3 PE45 specda"),
]


# ---------------------------------------------------------------- Part A: timing reports
def parse_paths(fn):
    txt = open(fn).read()
    out = []
    for b in txt.split("Slack (")[1:]:
        p = {"slack": float(re.match(r"\w+\)\s*:\s*(-?[\d.]+)", b).group(1))}
        m = re.search(r"Requirement:\s+([\d.]+)", b)
        p["req"] = float(m.group(1))
        m = re.search(r"Data Path Delay:\s+([\d.]+)ns\s+\(logic ([\d.]+)ns.*?route ([\d.]+)ns", b)
        p["dpd"], p["logic"], p["route"] = map(float, m.groups())
        p["levels"] = re.search(r"Logic Levels:\s+(.*)", b).group(1).strip()
        p["cls"] = "TB" if "TracebackLoop" in b else ("WF" if "Wavefront" in b else "other")
        # data-path segment: from the source sequential cell to the destination clock edge
        lines = b.split("\n")
        st = next(i for i, l in enumerate(lines)
                  if re.search(r"\b(URAM288|FDRE|FDSE|FDCE|FDPE|RAMB36E2|RAMB18E2|RAMS64E1|DSP48E2) \(Prop_", l))
        en = next(i for i in range(st, len(lines)) if "(clock " in lines[i])
        seg = lines[st:en]
        cells, nets = [], []
        for i, l in enumerate(seg):
            mc = re.search(r"(\w+) \(Prop_", l)
            if mc:
                d = None
                for k in range(i, min(i + 3, len(seg))):
                    mm = re.match(r"^\s+(?:\S+\s+)?(?:\w+ \(Prop_\S+\)\s*)?(-?[\d.]+)\s+(-?[\d.]+)\s+[rf]\s", seg[k])
                    if mm:
                        d = float(mm.group(1))
                        break
                cells.append((mc.group(1), d or 0.0))
            mn = re.search(r"net \(fo=(\d+), routed\)\s+([\d.]+)", l)
            if mn:
                nets.append((int(mn.group(1)), float(mn.group(2))))
        p["cells"], p["nets"] = cells, nets
        out.append(p)
    return out


def decompose(p):
    """Split path 0 into memory read (clk->q + output net), final fan-out net, carry/next-address, rest."""
    c, n = p["cells"], p["nets"]
    clk2q = c[0][1]
    dout = n[0][1]
    fan = n[-1][1]
    fan_fo = n[-1][0]
    carry = sum(d for t, d in c if t == "CARRY8")
    rest = p["dpd"] - clk2q - dout - fan - carry
    tmin = p["req"] - p["slack"]
    return dict(clk2q=clk2q, dout=dout, fan=fan, fan_fo=fan_fo, carry=carry, rest=rest,
                ovh=tmin - p["dpd"], tmin=tmin, fmax=1e3 / tmin)


def part_a(root):
    print("== A. Worst setup paths (path 0 of 20; classes over all 20)")
    hdr = f"{'build':22s} {'MHz':>5s} {'dpd':>5s} {'log%':>5s} {'rte%':>5s} {'lvl':>3s} {'20-path class':>13s} | " \
          f"{'clk2q':>5s} {'dout':>5s} {'carry':>5s} {'rest':>5s} {'fanout':>6s}(fo) {'ovh':>5s}"
    print(hdr)
    res = {}
    for b, lab in BUILDS:
        fn = os.path.join(root, "builds", b, "impl", "prescale_worst_setup.rpt")
        if not os.path.exists(fn):
            continue
        ps = parse_paths(fn)
        p = ps[0]
        d = decompose(p)
        cls = {}
        for q in ps:
            cls[q["cls"]] = cls.get(q["cls"], 0) + 1
        clss = " ".join(f"{k}{v}" for k, v in sorted(cls.items()))
        lvl = re.match(r"(\d+)", p["levels"]).group(1)
        seg = (f"{d['clk2q']:5.2f} {d['dout']:5.2f} {d['carry']:5.2f} {d['rest']:5.2f} "
               f"{d['fan']:6.2f}({d['fan_fo']:>2d}) {d['ovh']:5.2f}") if p["cls"] == "TB" else "(path 0 is wavefront)"
        print(f"{lab:22s} {d['fmax']:5.0f} {p['dpd']:5.2f} {100*p['logic']/p['dpd']:5.0f} {100*p['route']/p['dpd']:5.0f} "
              f"{lvl:>3s} {clss:>13s} | {seg}")
        res[b] = (p, d, cls)
    print("  dpd = data-path delay (ns); clk2q/dout = TB memory read (cell + its output net); carry = CARRY8 cells\n"
          "  (next-address subtract); fanout = last net into the TB memory ADDR/EN/BWE pins; rest = select/decode\n"
          "  logic + local nets; ovh = setup + skew + uncertainty. TB = path through TracebackLoop.")
    return res


# ---------------------------------------------------------------- Part B: cycle budget
def load_summary(root):
    rows = {}
    with open(os.path.join(root, "results", "summary.csv")) as f:
        for r in csv.DictReader(f):
            if r["run_kind"] == "full" and r["run_file"].endswith("_tput.json"):
                rows[r["build"]] = r
    return rows


def tb_steps(root):
    fn = os.path.join(root, "data", "cache", "full_n20000_L2048_s3_ib16", "oracle.txt")
    lens = [len(line.split()[5]) for line in open(fn)]
    lens.sort()
    return statistics.mean(lens), lens[int(0.99 * len(lens))]


def part_b(root):
    rows = load_summary(root)

    def cyc(build, blocks):
        r = rows[build]
        return blocks * 1e3 / float(r["aligns_per_kcycle_kernel"])

    c_nb1_bin = cyc("gl_bin_pe128_nb1_nk1_L2048_f149", 1)
    c_nb1_r3 = cyc("gl_r3_pe128_nb1_nk1_L2048_f119", 1)
    c16 = cyc("gl_r3_pe128_nb4_nk4_L2048", 16)
    c12 = cyc("gl_bin_pe128_nb4_nk3_L2048", 12)
    tb_mean, tb_p99 = tb_steps(root)
    T = tb_mean + TB_ITER_LAT
    C0 = c16  # per-block cycles of the 16-block r3 build: the configuration the engine would extend
    hls_sum = sum(HLS.values())
    resid = C0 - WF - T - hls_sum
    print("\n== B. Cycle budget per alignment, L2048 PE128 (cycles)")
    print(f"  measured: NB1 bin@149 {c_nb1_bin:,.0f}; NB1 r3@119 {c_nb1_r3:,.0f}; "
          f"r3 16 blk @135 {c16:,.0f}/block; bin 12 blk @142 {c12:,.0f}/block")
    print(f"  wavefront (L/PE)(L+PE-1)                {WF:6,d}  {100*WF/C0:4.1f} %")
    print(f"  traceback: mean path {tb_mean:,.0f} steps (p99 {tb_p99:,d}) + {TB_ITER_LAT} = {T:6,.0f}  {100*T/C0:4.1f} %")
    for k, v in HLS.items():
        print(f"  {k:55s} {v:6,d}  {100*v/C0:4.1f} %")
    print(f"  residual (launch, m_axi latency, FSM)                    {resid:6,.0f}  {100*resid/C0:4.1f} %")
    print(f"  => non-wavefront = {C0-WF:,.0f} cycles, of which traceback is only {T:,.0f}")
    # PE256 cross-check (not yet in summary.csv: results/*pe256_nb1*_tput.json, MHz from logs/hw/auto.log)
    import json
    for b, mhz in (("gl_bin_pe256_nb1_nk1_L2048", 154), ("gl_r3_pe256_nb1_nk1_L2048", 152)):
        fn = os.path.join(root, "results", b + "__full_n20000_s3_tput.json")
        if os.path.exists(fn):
            c256 = mhz * 1e6 / json.load(open(fn))["aligns_per_s_kernel"]
            wf256 = (L // 256) * (L + 256 - 1)
            print(f"  PE256 NB1 {b.split('_')[1]} @{mhz}: {c256:,.0f} cycles = WF {wf256:,d} + {c256-wf256:,.0f} non-WF; "
                  f"TB {100*T/c256:.1f} %")
    return C0, T


# ---------------------------------------------------------------- Part C: variants
def stage_ns(d, n_stages):
    """TB recurrence cut into n register stages (II=n or C-slow with n<=K), from the r3/bin NK5 path-0 segments.
    0.4 ns = FF clk->q + first local net, added to every stage that starts at a fabric register."""
    rd = d["clk2q"] + d["dout"] + 0.1 + d["ovh"]           # URAM read -> register
    if n_stages == 1:
        return d["tmin"]
    if n_stages == 2:                                       # register after the read only
        return max(rd, 0.4 + d["rest"] + d["carry"] + d["fan"] + d["ovh"])
    return max(rd, 0.4 + d["rest"] + d["ovh"], 0.4 + d["carry"] + d["fan"] + d["ovh"])


def nk5_efficiency(root, C0):
    """Measured r3 NB4NK5 aln/s vs blocks*f/C0 (C0 from the 16-block NK4 build)."""
    import json
    fn = os.path.join(root, "results", "gl_r3_pe128_nb4_nk5_L2048__full_n20000_s3_tput.json")
    j = json.load(open(fn))
    ideal = 20 * 95e6 / C0
    best = j["pairs"] / min(j["kernel_s"])
    return j["aligns_per_s_kernel"] / ideal, best / ideal, j["kernel_s"]


def part_c(C0, T, res, root):
    print("\n== C. Variants for r3 at 540 URAM (per-block cycles; break-even in MHz)")
    ref16 = MEAS["r3 16 blk (NB4NK4) @135"][3]
    eta, eta_best, reps = nk5_efficiency(root, C0)
    print(f"  NK5 delivery: measured 29,402 aln/s = {eta:.2f} x (20 blk x 95 MHz / {C0:,.0f}); best rep {eta_best:.2f};"
          f"\n  kernel_s reps {reps} (NK4 reps vary <4 %). Per-block cycles at NK5 = {C0/eta:,.0f} (median).")
    d = res["gl_r3_pe128_nb4_nk5_L2048"][1] if "gl_r3_pe128_nb4_nk5_L2048" in res else None
    blocks_dbl = URAM_SITES // (2 * URAM_PER_BLOCK["r3"])
    var = [  # name, blocks, cycles, TB stages, note
        ("baseline r3 NK5 (II=1)", 20, C0, 1, "measured 95 MHz"),
        ("private TB loop II=2", 20, C0 + T, 2, "pragma, no new hw"),
        ("private TB loop II=3", 20, C0 + 2 * T, 3, "pragma, no new hw"),
        ("shared C-slow K=2, no overlap", 20, C0 + T, 2, "10 engines"),
        ("shared C-slow K=4 (=NB), no overlap", 20, C0 + 3 * T, 3, "5 engines + 4:1 buses"),
        ("shared C-slow K=5, no overlap", 20, C0 + 4 * T, 3, "4 engines + 5:1 buses"),
        ("any K + full fill/TB overlap (2x TB mem)", blocks_dbl, C0 - T, 3, "54 URAM/blk"),
        ("read-ahead d=1 (2 ports, <=16 wrap stalls)", 20, C0 + 16, "d1", "ram_2p binding"),
        ("read-ahead d=2 (3 words, 2 banks)", 18, C0 + 16, 3, "30 URAM/blk"),
    ]
    print(f"  {'variant':42s} {'blk':>3s} {'cycles':>7s} {'xC0':>5s} {'f_be':>5s} {'f>16@135':>8s} {'(eta)':>6s} "
          f"{'TB est':>6s} | aln/s, eta=1, f=min(TB est, f_WF) f_WF={'135':>6s} {'150':>6s} {'177':>6s}  note")
    for name, nb, c, st, note in var:
        f_be = 95.0 * (c / nb) / (C0 / 20)  # clock to equal the unmodified 20-block design at its 95 MHz
        f16 = ref16 * c / nb / 1e6          # clock to equal r3 16 blk @135 (41,174), ideal delivery
        f16e = f16 / eta                    # same, with the measured NK5 delivery factor
        if d is None:
            ftb = float("nan")
        elif st == "d1":
            ftb = 1e3 / (d["tmin"] - d["fan"] - d["carry"])   # address issued from a register; read stays in loop
        else:
            ftb = 1e3 / stage_ns(d, st)
        tp = [nb * min(ftb, fw) * 1e6 / c for fw in (135, 150, 177)]
        print(f"  {name:42s} {nb:3d} {c:7,.0f} {c/C0:5.3f} {f_be:5.0f} {f16:8.0f} {f16e:6.0f} {ftb:6.0f} | "
              f"{'':36s} {tp[0]:6,.0f} {tp[1]:6,.0f} {tp[2]:6,.0f}  {note}")
    print(f"  f_be: clock at which the variant equals the unmodified 20-block r3 at 95 MHz. f>16@135: clock to equal\n"
          f"  the measured r3 16 blk @135 ({ref16:,.0f} aln/s) with ideal delivery; (eta): same with the measured NK5\n"
          f"  delivery factor {eta:.2f}. bin 12 blk @142 = {MEAS['bin 12 blk (NB4NK3) @142'][3]:,.0f}. "
          f"Multiply the aln/s columns by eta for NK5 as measured.")
    print("  TB est = TB-recurrence clock if the measured r3 NK5 path-0 segments are cut into the variant's stages\n"
          "  (no re-placement; shared engines also add K:1 muxes on 205-b read buses and K-way address fan-out,\n"
          "  not included). f_WF = wavefront-path clock: unmeasured at 540 URAM (all 20 reported paths are TB);\n"
          "  >=142 at 432 URAM (bin NK3 TB-limited there), 177 at L1024 16 blk (gl_bin_pe128_nb4_nk4_L1024, WF-limited).")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap.add_argument("--no-paths", action="store_true")
    a = ap.parse_args()
    res = {} if a.no_paths else part_a(a.root)
    C0, T = part_b(a.root)
    part_c(C0, T, res, a.root)


if __name__ == "__main__":
    main()

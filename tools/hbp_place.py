#!/usr/bin/env python3
"""Hard-block placement (hbp), RapidLayout-style: give every fill engine a compact, contiguous set of BRAM and DSP
sites, keep Vivado's relative arrangement of the blocks inside the engine, and let Vivado place everything else.

Input : <export_dir>/cells.tsv, sites.tsv from tcl/hbp_export.tcl (run on a placed checkpoint; its placement is the
        seed for each engine's internal arrangement and for which side of each cut an engine goes).
Output: <locs.tcl> with place_cell + IS_LOC_FIXED for the fill engines' RAMB36 / DSP48E2 cells, and a report.

Method
  1. Per SLR region (chip: pblock_dynamic_SLR<s>, CU k -> SLR (k-1) % 2 as in link.cfg; ooc: the clock regions the
     CU already uses), free RAMB36 sites are split among the engines by recursive balanced bisection: each cut is
     along the longer side of the current box, engines are ordered by their current centroid on that axis, so a CU's
     engines and each engine's neighbours stay together.
  2. DSP sites follow the same cuts (geometric cut taken from the BRAM cut; falls back to a count cut if one side is
     short), then each engine keeps the DSPs nearest its BRAM centroid.
  3. Inside an engine, an optimal assignment (Hungarian) maps each block's position, normalised to the engine's
     current bounding box, onto the new sites normalised to the new box: Vivado's topology, compacted.
  4. (--pblock SLACK, off by default) each engine's LOGIC is fenced too: the bisection tree is kept as a partition
     of the plane into disjoint boxes (one leaf box per engine, cut lines half-open), and the generated Tcl makes one
     child pblock per engine (PARENT = the die's pblock_dynamic_SLR<s>; ooc: no parent). Its SLICE range starts as
     the bounding box of the engine's new BRAM/DSP sites and grows until it holds (1+SLACK) x the engine's logic
     (LUT/8 or FF/16 slices, whichever is larger), clipped to the leaf box and to the parent pblock's SLICEs (so
     engines never overlap, stay on their die and out of the static shell). Members: all non-RAMB/DSP primitives of
     FillTask_<e>_U0, WalkTask_<e>_{0,1}_U0 and the req/words/jobs/crd/done FIFOs between them.
Usage: python3 tools/hbp_place.py <export_dir> <locs.tcl> [--mode chip|ooc] [--pblock SLACK]
"""
import re, sys, math, collections, argparse

def hungarian(cost):
    """Min-cost assignment, rows <= cols. cost: list of lists. Returns col index per row."""
    n, m = len(cost), len(cost[0])
    INF = float("inf")
    u = [0.0] * (n + 1); v = [0.0] * (m + 1); p = [0] * (m + 1); way = [0] * (m + 1)
    for i in range(1, n + 1):
        p[0] = i; j0 = 0
        minv = [INF] * (m + 1); used = [False] * (m + 1)
        while True:
            used[j0] = True; i0 = p[j0]; delta = INF; j1 = -1
            ci = cost[i0 - 1]
            for j in range(1, m + 1):
                if not used[j]:
                    cur = ci[j - 1] - u[i0] - v[j]
                    if cur < minv[j]: minv[j] = cur; way[j] = j0
                    if minv[j] < delta: delta = minv[j]; j1 = j
            for j in range(m + 1):
                if used[j]: u[p[j]] += delta; v[j] -= delta
                else: minv[j] -= delta
            j0 = j1
            if p[j0] == 0: break
        while True:
            j1 = way[j0]; p[j0] = p[j1]; j0 = j1
            if j0 == 0: break
    res = [0] * n
    for j in range(1, m + 1):
        if p[j]: res[p[j] - 1] = j - 1
    return res

# Tcl emitted with --pblock (sourced after the place_cell lines; runs in the caller's global scope, so hbp_run.tcl's
# $out is visible). Tolerant: every pblock command is caught and reported as HBP_PB_ERR instead of aborting the run.
PB_TCL = r"""
# ---- engine logic pblocks (tools/hbp_place.py --pblock) ----
set hbp_slack @SLACK@
array unset hbp_sl; array unset hbp_kpn_cells
# SLICE sites of a parent pblock (or the whole device): list of {name col row x y}
proc hbp_slices {par} {
  global hbp_sl
  if {[info exists hbp_sl($par)]} { return $hbp_sl($par) }
  if {$par ne ""} { set ss [get_sites -quiet -of_objects [get_pblocks $par] -filter {SITE_TYPE =~ SLICE*}] } \
  else { set ss [get_sites -quiet -filter {SITE_TYPE =~ SLICE*}] }
  set r {}
  foreach s $ss x [get_property RPM_X $ss] y [get_property RPM_Y $ss] {
    regexp {X(\d+)Y(\d+)} $s -> c w; lappend r [list $s $c $w $x $y]
  }
  set hbp_sl($par) $r; return $r
}
proc hbp_in {sl r b} {   ;# slices inside rect r (inclusive) and leaf box b (half-open)
  lassign $r x0 x1 y0 y1; lassign $b bx0 bx1 by0 by1
  set o {}
  foreach t $sl { lassign $t s c w x y
    if {$x >= $x0 && $x <= $x1 && $y >= $y0 && $y <= $y1 && $x > $bx0 && $x <= $bx1 && $y > $by0 && $y <= $by1} { lappend o $t } }
  return $o
}
proc hbp_ranges {sl} {   ;# per column contiguous row runs, columns with equal runs merged -> SLICE_X..Y..:SLICE_X..Y..
  array set col {}
  foreach t $sl { lappend col([lindex $t 1]) [lindex $t 2] }
  set runs {}
  foreach c [lsort -integer [array names col]] {
    set ys [lsort -integer -unique $col($c)]; set a [lindex $ys 0]; set p $a
    foreach y [lrange $ys 1 end] { if {$y != $p + 1} { lappend runs [list $c $a $p]; set a $y }; set p $y }
    lappend runs [list $c $a $p]
  }
  set out {}; set cur {}
  foreach r [lsort -command {apply {{a b} { set d [expr {[lindex $a 1] - [lindex $b 1]}]; if {$d} { return $d }
      set d [expr {[lindex $a 2] - [lindex $b 2]}]; if {$d} { return $d }; return [expr {[lindex $a 0] - [lindex $b 0]}] }}} $runs] {
    lassign $r c a p
    if {$cur ne "" && [lindex $cur 2] == $a && [lindex $cur 3] == $p && [lindex $cur 1] == $c - 1} { lset cur 1 $c } \
    else { if {$cur ne ""} { lappend out $cur }; set cur [list $c $c $a $p] }
  }
  if {$cur ne ""} { lappend out $cur }
  set rr {}
  foreach q $out { lassign $q c0 c1 a p; lappend rr "SLICE_X${c0}Y${a}:SLICE_X${c1}Y${p}" }
  return $rr
}
# Logic partition: the BRAM bisection tree from hbp_place.py (same cut axes, same engine order on each side), but each
# cut placed where it splits the parent's SLICEs in proportion to the engine counts. BRAM-count cuts leave some
# engines a strip one BRAM column pair wide, far too few SLICEs for ~24k LUTs. Half-open boxes: disjoint by construction.
proc hbp_tree {args} { if {[catch {hbp_tree1 {*}$args} e]} { puts "HBP_PB_ERR tree [lindex $args 0]: $e" } }
proc hbp_tree1 {par root tree} {
  global hbp_leaf
  set sl [hbp_in [hbp_slices $par] {-1e9 1e9 -1e9 1e9} $root]
  hbp_cut $sl $root $tree
}
proc hbp_cut {sl box tree} {
  global hbp_leaf
  if {[llength $tree] == 1} { set hbp_leaf([lindex $tree 0]) $box; return }
  lassign $tree ax na nb ta tb
  set i [expr {$ax eq "x" ? 3 : 4}]
  set sl [lsort -real -index $i $sl]
  set c [expr {int(round([llength $sl] * double($na) / ($na + $nb)))}]
  set cpos [expr {([lindex $sl [expr {$c - 1}] $i] + [lindex $sl $c $i]) / 2.0}]
  lassign $box x0 x1 y0 y1
  if {$ax eq "x"} { set ba [list $x0 $cpos $y0 $y1]; set bb [list $cpos $x1 $y0 $y1] } \
  else            { set ba [list $x0 $x1 $y0 $cpos]; set bb [list $x0 $x1 $cpos $y1] }
  set sa {}; set sb {}
  foreach t $sl { if {[lindex $t $i] <= $cpos} { lappend sa $t } else { lappend sb $t } }
  hbp_cut $sa $ba $ta; hbp_cut $sb $bb $tb
}
set hbp_pb_rep {}
proc hbp_pb {args} { if {[catch {hbp_pb1 {*}$args} e]} { puts "HBP_PB_ERR [lindex $args 0]: $e" } }
proc hbp_pb1 {name par kpn subs bb} {
  global hbp_slack hbp_kpn_cells hbp_pb_rep hbp_leaf
  set leaf $hbp_leaf($name)
  if {$par ne "" && [get_pblocks -quiet $par] eq ""} { puts "HBP_PB_ERR $name: parent $par not found"; return }
  if {![info exists hbp_kpn_cells($kpn)]} {
    set hbp_kpn_cells($kpn) [get_cells -quiet -hier -filter "IS_PRIMITIVE && NAME =~ $kpn/* && REF_NAME !~ RAMB* && REF_NAME != DSP48E2 && REF_NAME !~ URAM* && REF_NAME !~ BUFG*"]
  }
  set cnt {}; set ex {}
  foreach sub $subs {
    lappend cnt "$sub=[llength [filter -quiet $hbp_kpn_cells($kpn) "NAME =~ $kpn/$sub/*"]]"
    lappend ex "NAME =~ $kpn/$sub/*"
  }
  set cells [filter -quiet $hbp_kpn_cells($kpn) [join $ex { || }]]
  set nff [llength [filter -quiet $cells {REF_NAME =~ FD*}]]
  set nlut [llength [filter -quiet $cells {REF_NAME =~ LUT* || REF_NAME =~ SRL*}]]
  set ram [filter -quiet $cells {REF_NAME =~ RAM*}]
  foreach r [expr {[llength $ram] ? [get_property REF_NAME $ram] : {}}] {
    switch -glob -- $r { RAM32M16 - RAM64M8 { incr nlut 8 } RAM32M - RAM64M { incr nlut 4 } RAM*X1D - RAM128X1S { incr nlut 2 }
                         RAM256X1S - RAM128X1D { incr nlut 4 } RAM256X1D { incr nlut 8 } default { incr nlut } }
  }
  set need [expr {max($nlut / 8.0, $nff / 16.0)}]; set tgt [expr {(1.0 + $hbp_slack) * $need}]
  set sl [hbp_in [hbp_slices $par] {-1e9 1e9 -1e9 1e9} $leaf]   ;# the leaf's SLICEs inside the parent
  set lx [lsort -real [lmap t $sl {lindex $t 3}]]; set ly [lsort -real [lmap t $sl {lindex $t 4}]]
  lassign $bb x0 x1 y0 y1
  set ins [hbp_in $sl [list $x0 $x1 $y0 $y1] {-1e9 1e9 -1e9 1e9}]; set it 0
  while {[llength $ins] < $tgt && [llength $ins] < [llength $sl]} {   ;# grow each side by 2 % of the size (>= 4 RPM)
    set dx [expr {max(4.0, 0.02 * ($x1 - $x0))}]; set dy [expr {max(4.0, 0.02 * ($y1 - $y0))}]
    set x0 [expr {max([lindex $lx 0], $x0 - $dx)}]; set x1 [expr {min([lindex $lx end], $x1 + $dx)}]
    set y0 [expr {max([lindex $ly 0], $y0 - $dy)}]; set y1 [expr {min([lindex $ly end], $y1 + $dy)}]
    set ins [hbp_in $sl [list $x0 $x1 $y0 $y1] {-1e9 1e9 -1e9 1e9}]; incr it
  }
  set rg [hbp_ranges $ins]
  set nleaf [llength $sl]
  set m "HBP_PB $name parent=[expr {$par eq {} ? {-} : $par}] leaf=[join [lmap v $leaf {format %.0f $v}] ,] leaf_slices=$nleaf rect=[join [lmap v [list $x0 $x1 $y0 $y1] {format %.0f $v}] ,] cells=[llength $cells] lut=$nlut ff=$nff need_slices=[format %.0f $need] slices=[llength $ins] cap/need=[format %.2f [expr {$need > 0 ? [llength $ins] / $need : 0}]] ranges=[llength $rg] grow_steps=$it ([join $cnt { }])"
  puts $m; lappend hbp_pb_rep $m
  if {[llength $ins] < $tgt} { puts "HBP_PB_WARN $name: leaf box holds only [llength $ins] slices < target [format %.0f $tgt]" }
  if {[llength $cells] == 0 || [llength $rg] == 0} { puts "HBP_PB_ERR $name: no cells or no slices"; return }
  if {[catch {
    set pb [create_pblock $name]
    if {$par ne ""} { set_property PARENT [get_pblocks $par] $pb }
    resize_pblock $pb -add $rg
    add_cells_to_pblock $pb $cells
  } e]} { puts "HBP_PB_ERR $name: $e" }
}
proc hbp_pb_done {} { if {[catch hbp_pb_done1 e]} { puts "HBP_PB_ERR done: $e" } }
proc hbp_pb_done1 {} {
  global out hbp_pb_rep
  set pbs [get_pblocks -quiet hbp_cu*]
  puts "HBP_PB created [llength $pbs] engine pblocks"
  if {![llength $pbs]} { return }
  foreach p $pbs { puts "HBP_PB_CHECK $p parent=[get_property PARENT $p] cells=[llength [get_cells -quiet -of_objects $p]] grid=[get_property GRID_RANGES $p]" }
  if {[info exists out] && $out ne ""} {
    file mkdir $out
    set f [open $out/pblocks.txt w]; puts $f [join $hbp_pb_rep "\n"]; close $f
    file delete $out/pblock_util_preplace.rpt   ;# -pblocks takes one pblock in 2025.1
    foreach p $pbs { catch { report_utilization -pblocks $p -append -file $out/pblock_util_preplace.rpt } e }
  }
}
"""

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exp"); ap.add_argument("out")
    ap.add_argument("--mode", default="chip", choices=["chip", "ooc"])
    ap.add_argument("--pblock", type=float, default=None, metavar="SLACK",
                    help="also fence each engine's logic in a child pblock with this logic-capacity slack (e.g. 0.2)")
    a = ap.parse_args()
    sites = {}
    for l in open(f"{a.exp}/sites.tsv"):
        s, t, x, y, cr, slr, pb, used = l.rstrip("\n").split("\t")
        sites[s] = dict(t=t, x=float(x), y=float(y), cr=cr, slr=slr, pb=pb, used=used == "1")
    try:   # sites place_cell refuses ("loc is blocked": U50 static routing; HBP_PLACE_ERR lines of an earlier run)
        for l in open(f"{a.exp}/blocked.tsv"):
            s = l.split("\t")[0].strip()
            if s in sites: sites[s]["used"] = True; sites[s]["prohibit"] = True
    except FileNotFoundError:
        pass
    eng = collections.defaultdict(lambda: {"b": [], "d": []})   # (cu, e) -> blocks
    kpn = {}                                                      # cu -> hierarchical KPN instance
    for l in open(f"{a.exp}/cells.tsv"):
        c, ref, loc = l.rstrip("\n").split("\t")
        m = re.search(r"FillTask_(\d+)_U0/", c)
        if not m or ref not in ("RAMB36E2", "DSP48E2") or loc not in sites: continue
        cu = re.search(r"seq_align_multiple_static_(\d+)", c)
        key = (int(cu.group(1)) if cu else 1, int(m.group(1)))
        eng[key]["b" if ref == "RAMB36E2" else "d"].append((c, loc))
        kpn[key[0]] = c[:m.start() - 1]
    mine = {loc for k in eng for t in "bd" for _, loc in eng[k][t]}
    # regions
    regions = collections.defaultdict(list)   # region id -> engine keys
    for k in sorted(eng):
        if a.mode == "chip": regions[f"pblock_dynamic_SLR{(k[0] - 1) % 2}"].append(k)
        else: regions["ooc"].append(k)
    lines, rep, pbs, trees = [], [], [], []
    for rid, keys in regions.items():
        if a.mode == "chip":
            ok = lambda s: sites[s]["pb"] == rid and not sites[s]["used"]
        else:
            crs = {sites[loc]["cr"] for k in keys for t in "bd" for _, loc in eng[k][t]}
            ok = lambda s: sites[s]["cr"] in crs and (not sites[s]["used"] or s in mine) and not sites[s].get("prohibit")
        B = [s for s in sites if sites[s]["t"] == "RAMB36" and ok(s)]
        D = [s for s in sites if sites[s]["t"] == "DSP48E2" and ok(s)]
        need_b = sum(len(eng[k]["b"]) for k in keys); need_d = sum(len(eng[k]["d"]) for k in keys)
        rep.append(f"{rid}: engines {len(keys)} need RAMB36 {need_b} / free {len(B)}, DSP {need_d} / free {len(D)}")
        if need_b > len(B) or need_d > len(D): sys.exit("not enough sites in " + rid + ": " + rep[-1])
        cen = {k: tuple(sum(sites[loc][ax] for t in "bd" for _, loc in eng[k][t]) /
                        (len(eng[k]["b"]) + len(eng[k]["d"])) for ax in "xy") for k in keys}
        leaf = {}; lbox = {}
        INF = 1e9
        def split(bs, ds, ks, box=(-INF, INF, -INF, INF)):   # box: xlo < x <= xhi, ylo < y <= yhi
            if len(ks) == 1: leaf[ks[0]] = (bs, ds); lbox[ks[0]] = box; return f"hbp_cu{ks[0][0]}_e{ks[0][1]}"
            xs = [sites[s]["x"] for s in bs]; ys = [sites[s]["y"] for s in bs]
            ax = "x" if (max(xs) - min(xs)) >= (max(ys) - min(ys)) else "y"
            ai = 0 if ax == "x" else 1
            ks = sorted(ks, key=lambda k: cen[k][ai])
            h = len(ks) // 2; ka, kb = ks[:h], ks[h:]
            na = sum(len(eng[k]["b"]) for k in ka)
            bs = sorted(bs, key=lambda s: (sites[s][ax], sites[s]["y" if ax == "x" else "x"]))
            spare = len(bs) - sum(len(eng[k]["b"]) for k in ks)
            cut = na + spare * na // max(1, na + sum(len(eng[k]["b"]) for k in kb))   # share spare sites
            ba, bb = bs[:cut], bs[cut:]
            cpos = (sites[ba[-1]][ax] + sites[bb[0]][ax]) / 2
            nda = sum(len(eng[k]["d"]) for k in ka); ndb = sum(len(eng[k]["d"]) for k in kb)
            da = [s for s in ds if sites[s][ax] <= cpos]; db = [s for s in ds if sites[s][ax] > cpos]
            if len(da) < nda or len(db) < ndb:   # geometric cut leaves one side short: cut by count instead
                ds = sorted(ds, key=lambda s: sites[s][ax])
                c2 = max(nda, min(len(ds) - ndb, len(da)))
                da, db = ds[:c2], ds[c2:]
            if ax == "x": boxa = (box[0], cpos, box[2], box[3]); boxb = (cpos, box[1], box[2], box[3])
            else:         boxa = (box[0], box[1], box[2], cpos); boxb = (box[0], box[1], cpos, box[3])
            return f"{ax} {len(ka)} {len(kb)} {{{split(ba, da, ka, boxa)}}} {{{split(bb, db, kb, boxb)}}}"
        tree = split(B, D, keys)
        if a.pblock is not None:   # root box: chip = the parent pblock (clipped in Tcl); ooc = around the CU's sites
            xs = [sites[s]["x"] for s in B + D]; ys = [sites[s]["y"] for s in B + D]
            root = (-INF, INF, -INF, INF) if a.mode == "chip" else (min(xs) - 100, max(xs) + 100, min(ys) - 100, max(ys) + 100)
            trees.append((rid if a.mode == "chip" else "", root, tree))
        for k in keys:
            bs, ds = leaf[k]
            bc = (sum(sites[s]["x"] for s in bs) / len(bs), sum(sites[s]["y"] for s in bs) / len(bs))
            for t, pool in (("b", bs), ("d", ds)):
                blk = eng[k][t]
                if not blk: continue
                pool = sorted(pool, key=lambda s: math.hypot(sites[s]["x"] - bc[0], sites[s]["y"] - bc[1]))[:len(blk)]
                def norm(pts):
                    x0 = min(p[0] for p in pts); x1 = max(p[0] for p in pts); y0 = min(p[1] for p in pts); y1 = max(p[1] for p in pts)
                    return [((p[0] - x0) / max(1e-9, x1 - x0), (p[1] - y0) / max(1e-9, y1 - y0)) for p in pts]
                op = norm([(sites[l]["x"], sites[l]["y"]) for _, l in blk])
                npos = norm([(sites[s]["x"], sites[s]["y"]) for s in pool])
                cost = [[(o[0] - q[0]) ** 2 + (o[1] - q[1]) ** 2 for q in npos] for o in op]
                asg = hungarian(cost)
                for (c, _), j in zip(blk, asg): lines.append((c, pool[j]))
            def span(locs):
                xs = [sites[l]["x"] for l in locs]; ys = [sites[l]["y"] for l in locs]
                return f"{max(xs) - min(xs):.0f}x{max(ys) - min(ys):.0f} in {len({sites[l]['cr'] for l in locs})} CR"
            old = [l for t in "bd" for _, l in eng[k][t]]
            new = [s for c, s in lines if re.search(rf"FillTask_{k[1]}_U0/", c) and (a.mode == "ooc" or f"seq_align_multiple_static_{k[0]}/" in c)]
            rep.append(f"  CU{k[0]} engine {k[1]}: old span {span(old)} -> new {span(new)}")
            if a.pblock is not None:
                bx = lbox[k]
                inb = lambda l: bx[0] < sites[l]["x"] <= bx[1] and bx[2] < sites[l]["y"] <= bx[3]
                out_b = sum(not inb(l) for l in new)
                xs = [sites[l]["x"] for l in new]; ys = [sites[l]["y"] for l in new]
                pbs.append((k, rid if a.mode == "chip" else "", bx, (min(xs), max(xs), min(ys), max(ys))))
                fmt = lambda v: "inf" if abs(v) >= INF else f"{v:.0f}"
                rep.append(f"    BRAM leaf box x ({fmt(bx[0])},{fmt(bx[1])}] y ({fmt(bx[2])},{fmt(bx[3])}]; "
                           f"{out_b} of {len(new)} hard blocks outside it")
    assert len({s for _, s in lines}) == len(lines), "site used twice"
    if a.pblock is not None:   # leaf boxes must be pairwise disjoint within a region (true by construction; check)
        for i, (ki, ri, bi, _) in enumerate(pbs):
            for kj, rj, bj, _ in pbs[i + 1:]:
                if ri == rj and bi[0] < bj[1] and bj[0] < bi[1] and bi[2] < bj[3] and bj[2] < bi[3]:
                    sys.exit(f"leaf boxes of {ki} and {kj} overlap: {bi} {bj}")
        rep.append(f"pblocks: {len(pbs)} engine leaf boxes, pairwise disjoint per region; slack {a.pblock}")
    with open(a.out, "w") as f:
        f.write("# generated by tools/hbp_place.py from " + a.exp + "\n")
        # batches of 200; if a batch fails (e.g. a blocked site), place its cells one by one and report the misses
        f.write("set hbp_unplaced {}\n"
                "proc hbp_place {l} { global hbp_unplaced; if {[catch {place_cell $l} e]} { set n 0\n"
                "  foreach {c s} $l { if {[catch {place_cell [list $c $s]} e]} { incr n; lappend hbp_unplaced $c; puts \"HBP_PLACE_ERR $c $s: $e\" } }\n"
                "  puts \"HBP_PLACE_ERR batch: $n cells left unplaced\" } }\n")
        for i in range(0, len(lines), 200):
            chunk = lines[i:i + 200]
            f.write("hbp_place [list " + " ".join(f"{{{c}}} {s}" for c, s in chunk) + "]\n")
        f.write("set hbp_fix [list " + " ".join(f"{{{c}}}" for c, _ in lines) + "]\n"
                "foreach c $hbp_unplaced { set i [lsearch -exact $hbp_fix $c]; if {$i >= 0} { set hbp_fix [lreplace $hbp_fix $i $i] } }\n"
                "set_property IS_LOC_FIXED true [get_cells $hbp_fix]\n"
                "puts \"HBP_PLACE fixed [llength $hbp_fix] cells, [llength $hbp_unplaced] left to the placer\"\n")
        if a.pblock is not None:
            f.write(PB_TCL.replace("@SLACK@", str(a.pblock)))
            for par, root, tree in trees:
                f.write(f"hbp_tree {{{par}}} {{{' '.join(f'{v:.6g}' for v in root)}}} {{{tree}}}\n")
            for k, par, bx, bb in pbs:
                cu, e = k
                fifos = [f"{n}_{e}_{w}_U" for n in ("words", "jobs", "req") for w in (0, 1)]
                fifos += [f"{n}{'' if 2 * e + w == 0 else '_' + str(2 * e + w)}_U" for n in ("crd", "done") for w in (0, 1)]
                subs = [f"FillTask_{e}_U0", f"WalkTask_{e}_0_U0", f"WalkTask_{e}_1_U0"] + fifos
                f.write(f"hbp_pb hbp_cu{cu}_e{e} {{{par}}} {{{kpn[cu]}}} {{{' '.join(subs)}}} "
                        f"{{{' '.join(f'{v:.6g}' for v in bb)}}}\n")
            f.write("hbp_pb_done\n")
    open(a.out + ".report.txt", "w").write("\n".join(rep) + "\n")
    print("\n".join(rep)); print(f"wrote {len(lines)} placements -> {a.out}")

if __name__ == "__main__":
    main()

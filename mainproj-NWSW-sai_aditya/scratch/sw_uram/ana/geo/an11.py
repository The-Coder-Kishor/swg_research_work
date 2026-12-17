"""Capacity analysis of the 120-array rtl11 routed checkpoint.
Usage: python -I an11.py <dir with cells.txt.gz kforeign.txt sforeign.txt sites.txt.gz paths.txt.gz>
"""
import gzip, re, sys, statistics as st
from collections import defaultdict, Counter

d = sys.argv[1]
site = {}          # name -> (type, x, y, cr, slr)
for ln in gzip.open(d + '/sites.txt.gz', 'rt'):
    p = ln.split()
    if len(p) < 5: continue
    site[p[0]] = (p[1], int(p[2]), int(p[3]), p[4], int(re.search(r'Y(\d+)', p[4]).group(1)) // 4)

def kind(s):
    t = site[s][0] if s in site else ''
    if t.startswith('SLICE'): return 'S'
    if t.startswith('URAM'): return 'U'
    if t.startswith('RAMB18'): return 'B18'
    if t.startswith('RAMB36'): return 'B36'
    return ''

# cell LOCs may be BEL-level for some primitives; normalise to site
def norm(l):
    return l.split('/')[0]

unit_sites = defaultdict(set)
unit_cells = Counter()
for ln in gzip.open(d + '/cells.txt.gz', 'rt'):
    p = ln.split()
    if len(p) < 4: continue
    u = int(p[0]); l = norm(p[3])
    unit_cells[u] += 1
    if l in site: unit_sites[u].add(l)

def rd(fn):
    s = set()
    for ln in open(d + '/' + fn):
        p = ln.split()
        if p and norm(p[0]) in site: s.add(norm(p[0]))
    return s
kf = rd('kforeign.txt'); sf = rd('sforeign.txt')

used_by_unit = defaultdict(set)
for u, ss in unit_sites.items():
    for s in ss: used_by_unit[s].add(u)
used = set(used_by_unit) | kf | sf

NU = len(unit_sites)
print(f'units {NU}, sites {len(site)}')

# ---- per SLR / per clock region totals
def tab(keyf):
    T = defaultdict(Counter)
    for s, (t, x, y, cr, slr) in site.items():
        k = kind(s); key = keyf(s)
        T[key][k + '_tot'] += 1
        if s in used: T[key][k + '_used'] += 1
        if s in used_by_unit: T[key][k + '_unit'] += 1
        if s in kf and s not in used_by_unit: T[key][k + '_kother'] += 1
        if s in sf and s not in used_by_unit and s not in kf: T[key][k + '_shell'] += 1
    return T

S = tab(lambda s: site[s][4])
print('\nSLR  slices_tot used(%)  unit  kernel_other  shell_only  free | URAM tot/used | RAMB18 tot/used')
for k in sorted(S):
    c = S[k]
    print(f"SLR{k} {c['S_tot']:6d} {c['S_used']:6d} ({100*c['S_used']/c['S_tot']:.1f}%) {c['S_unit']:6d} {c['S_kother']:6d} {c['S_shell']:6d} {c['S_tot']-c['S_used']:6d} | {c['U_tot']}/{c['U_used']} | {c['B18_tot']}/{c['B18_used']}")

# ---- per unit
uslr = {}; ucr = {}; uslices = {}; uuram = {}
for u, ss in unit_sites.items():
    sl = [s for s in ss if kind(s) == 'S']
    uslices[u] = len(sl)
    uuram[u] = sum(1 for s in ss if kind(s) == 'U')
    uslr[u] = Counter(site[s][4] for s in sl).most_common(1)[0][0]
    ucr[u] = Counter(site[s][3] for s in sl).most_common(1)[0][0]
print('\nslices per array: median %d, min %d, max %d, mean %.0f' % (st.median(uslices.values()), min(uslices.values()), max(uslices.values()), st.mean(uslices.values())))
print('URAM per array:', Counter(uuram.values()))
shared = sum(1 for s, us in used_by_unit.items() if len(us) > 1 and kind(s) == 'S')
print('slices shared by >1 array:', shared)
for k in sorted(S):
    us = [u for u in uslr if uslr[u] == k]
    print(f'SLR{k}: {len(us)} arrays, median slices/array {st.median([uslices[u] for u in us]):.0f}')
kother_per_array = sum(S[k]['S_kother'] for k in S) / NU
print('non-array kernel slices per array: %.1f' % kother_per_array)

# ---- per-unit worst slack and near-critical count
worst = {}; ncrit = Counter()
for ln in gzip.open(d + '/paths.txt.gz', 'rt'):
    p = ln.split()
    sl = float(p[0])
    m = re.search(r'units\[(\d+)\]', p[7]) or re.search(r'units\[(\d+)\]', p[6])
    if not m: continue
    u = int(m.group(1))
    ncrit[u] += 1
    if u not in worst or sl < worst[u]: worst[u] = sl
for k in sorted(S):
    us = [u for u in uslr if uslr[u] == k]
    ws = [worst.get(u, 0.1) for u in us]
    print(f'SLR{k}: median per-array worst slack {st.median(ws):+.3f}, arrays failing {sum(1 for w in ws if w < 0)}, near-critical endpoints {sum(ncrit[u] for u in us)}')

# ---- per clock region
C = tab(lambda s: site[s][3])
arr_cr = Counter(ucr.values())
print('\nCR     slices used%  free | arrays | URAM free | RAMB18 free | median worst slack of its arrays')
rows = []
for cr in sorted(C, key=lambda c: (int(re.search(r'Y(\d+)', c).group(1)), int(re.search(r'X(\d+)', c).group(1)))):
    c = C[cr]
    if c['S_tot'] == 0: continue
    us = [u for u in ucr if ucr[u] == cr]
    ws = st.median([worst.get(u, 0.1) for u in us]) if us else float('nan')
    rows.append((cr, c))
    print(f"{cr:7s} {c['S_tot']:5d} {100*c['S_used']/c['S_tot']:5.1f} {c['S_tot']-c['S_used']:5d} | {arr_cr[cr]:3d} | {c['U_tot']-c['U_used']:4d} | {c['B18_tot']-c['B18_used']:5d} | {ws:+.3f}")

# ---- capacity: how many more arrays fit at a slice-density cap, per SLR,
# and how many of them have free URAM (2 per array) vs only BRAM (25 RAMB18) in the same clock region
med = st.median(uslices.values()) + kother_per_array
print('\nper extra array: %.0f slices (median array + its share of non-array kernel logic)' % med)
for cap in (0.80, 0.83, 0.86, 0.88, 0.90):
    tot = 0; uo = 0; bo = 0; line = []
    for cr, c in rows:
        room = int((cap * c['S_tot'] - c['S_used']) // med)
        if room <= 0: continue
        uf = (c['U_tot'] - c['U_used']) // 2
        bf = (c['B18_tot'] - c['B18_used']) // 25
        nu = min(room, uf); nb = min(room - nu, bf)
        tot += nu + nb; uo += nu; bo += nb
        line.append(f'{cr}:{nu}U+{nb}B')
    print(f'cap {cap:.0%}: +{tot} arrays ({uo} URAM, {bo} BRAM) -> {NU + tot} total | ' + ' '.join(line))

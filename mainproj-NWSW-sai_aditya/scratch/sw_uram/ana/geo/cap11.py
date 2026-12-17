"""Corrected capacity: RAMB18 = 2 per BRAM tile (RAMB181 site list = one per tile), per-CR fill caps."""
import gzip, re, sys
from collections import defaultdict, Counter
d = sys.argv[1]
site = {}
for ln in gzip.open(d + '/sites.txt.gz', 'rt'):
    p = ln.split()
    site[p[0]] = (p[1], p[4])
used = set()
for ln in gzip.open(d + '/cells.txt.gz', 'rt'):
    p = ln.split()
    if len(p) > 3: used.add(p[3].split('/')[0])
for fn in ('kforeign.txt', 'sforeign.txt'):
    for ln in open(d + '/' + fn): used.add(ln.split()[0].split('/')[0])
C = defaultdict(Counter)
for s, (t, cr) in site.items():
    k = 'S' if t.startswith('SLICE') else 'U' if t.startswith('URAM') else 'B' if t.startswith('RAMB') else ''
    C[cr][k] += 1
    if s in used: C[cr][k + 'u'] += 1
# BRAM tiles: RAMB36 sites (used as 36) + RAMB181/RAMB180 listing = one entry per tile
# a tile is 'used' if its listed site is used (shell BRAM); free RAMB18 = 2 * free tiles
PER = 601
def y(cr): return int(re.search(r'Y(\d+)', cr).group(1))
def x(cr): return int(re.search(r'X(\d+)', cr).group(1))
for fill in (0.90, 0.93, 0.95):
    out = {0: [0, 0, 0], 1: [0, 0, 0]}
    det = []
    for cr in sorted(C, key=lambda c: (y(c), x(c))):
        c = C[cr]
        if not c['S']: continue
        room = int((fill * c['S'] - c['Su']) // PER)
        if room <= 0: continue
        uf = (c['U'] - c['Uu']) // 2
        bf = 2 * (c['B'] - c['Bu']) // 25
        nu = min(room, uf); nb = min(room - nu, bf); nl = room - nu - nb
        o = out[y(cr) // 4]; o[0] += nu; o[1] += nb; o[2] += nl
        det.append(f'{cr}:{nu}U/{nb}B' + (f'/{nl}noMem' if nl else ''))
    t = sum(sum(v[:2]) for v in out.values())
    print(f'fill {fill:.0%}: SLR0 +{out[0][0]}U +{out[0][1]}B (slices for {out[0][2]} more w/o local mem), SLR1 +{out[1][0]}U +{out[1][1]}B (+{out[1][2]} w/o local mem) => +{t} arrays with local memory -> {120 + t}')
    print('   ', ' '.join(det))

print('\nNo per-CR rounding: room at a per-CR fill cap (slices/601), free URAM/2, free RAMB18/25, by SLR and column')
for fill in (0.93, 0.95):
    for slr in (0, 1):
        tot = Counter()
        cols = defaultdict(Counter)
        for cr, c in C.items():
            if not c['S'] or y(cr) // 4 != slr: continue
            r = max(0.0, fill * c['S'] - c['Su']) / PER
            uf = (c['U'] - c['Uu']) / 2; bf = 2 * (c['B'] - c['Bu']) / 25
            tot['room'] += r; tot['U'] += uf; tot['B'] += bf
            cols[x(cr)]['room'] += r; cols[x(cr)]['U'] += uf; cols[x(cr)]['B'] += bf
        print(f"fill {fill:.0%} SLR{slr}: slice room {tot['room']:.1f} arrays | URAM for {tot['U']:.0f} | BRAM for {tot['B']:.1f}")
        print('    ' + '  '.join(f"X{k}: room {v['room']:.1f} U {v['U']:.0f} B {v['B']:.1f}" for k, v in sorted(cols.items())))

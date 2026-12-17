import gzip,re,sys,collections as C,statistics as S
od=sys.argv[1]
pos={};cr={};typ={}
for l in gzip.open(od+'/sites.txt.gz','rt'):
    f=l.split(); pos[f[0]]=(int(f[2]),int(f[3])); cr[f[0]]=f[4]; typ[f[0]]=f[1]
slices=[s for s in pos if typ[s].startswith('SLICE')]
def grp(rel):
    if rel.startswith('arr/chain/'): return 'PE chain'
    if rel.startswith('arr/'): return 'array non-PE (URAM ctrl/traceback)'
    if rel.startswith('seg['): return 'unit opbuf (960b shift reg+en)'
    return 'unit other'
cells=C.defaultdict(list); sg=C.defaultdict(lambda:C.defaultdict(set)); nc=C.Counter(); ff=C.Counter(); lut=C.Counter()
for l in gzip.open(od+'/cells.txt.gz','rt'):
    f=l.split()
    if len(f)<4 or f[3] not in pos or not typ[f[3]].startswith('SLICE'): continue
    u=int(f[0]); g=grp(f[1]); nc[g]+=1; sg[g][u].add(f[3]); cells[u].append((g,f[3]))
    if f[2].startswith('FD'): ff[g]+=1
    if f[2].startswith('LUT'): lut[g]+=1
NA=len(cells); print('arrays',NA)
print('group: cells/array FF/array LUT/array slices touched/array')
for g in sorted(nc,key=lambda k:-nc[k]): print('  %-38s %7.0f %6.0f %6.0f %6.0f'%(g,nc[g]/NA,ff[g]/NA,lut[g]/NA,S.mean(len(v) for v in sg[g].values())))
own=C.defaultdict(set)
for u,v in cells.items():
    for g,s in v: own[s].add(u)
fo={}
for l in open(od+'/foreign.txt'):
    a=l.split()
    if a[0] in pos and typ[a[0]].startswith('SLICE'): fo[a[0]]=int(a[1])
used=set(own)|set(fo)
print('slices used %.1f%%; slices with 2+ arrays %d (%.1f%% of array slices); free %d'%(100*len(used)/len(slices),sum(len(v)>1 for v in own.values()),100*sum(len(v)>1 for v in own.values())/len(own),len(slices)-len(used)))
cent={}
for u,v in cells.items():
    p=[pos[s] for g,s in v if g=='PE chain']; cent[u]=(S.median(a for a,b in p),S.median(b for a,b in p))
print('distance from own PE-chain centre: median, p90, %>600')
for G in sorted(nc):
    d=[abs(pos[s][0]-cent[u][0])+abs(pos[s][1]-cent[u][1]) for u,v in cells.items() for g,s in v if g==G]
    d.sort(); print('  %-38s %6.0f %6.0f %5.1f'%(G,d[len(d)//2],d[int(.9*len(d))],100*sum(x>600 for x in d)/len(d)))

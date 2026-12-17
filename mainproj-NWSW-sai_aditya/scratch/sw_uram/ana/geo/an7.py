import gzip,re,json,collections as C,statistics as S
od='a120'
pos={};cr={};typ={}
for l in gzip.open(od+'/sites.txt.gz','rt'):
    f=l.split(); pos[f[0]]=(int(f[2]),int(f[3])); cr[f[0]]=f[4]; typ[f[0]]=f[1]
uu=C.defaultdict(set); usedU=set(); pe=C.defaultdict(list)
for l in gzip.open(od+'/cells.txt.gz','rt'):
    f=l.split()
    if len(f)<4 or f[3] not in pos: continue
    if f[2].startswith('URAM'): uu[int(f[0])].add(f[3]); usedU.add(f[3])
    if 'chain/g[' in f[1] and typ[f[3]].startswith('SLICE'): pe[int(f[0])].append(f[3])
for l in open(od+'/foreign.txt'):
    a=l.split()
    if a[0].startswith('URAM'): usedU.add(a[0])
w={}
for l in gzip.open(od+'/paths.txt.gz','rt'):
    f=l.split(); m=re.search(r'units\[(\d+)\]\.u/arr/chain',f[7])
    if m and '/arr/chain' in f[6]: x=int(m.group(1)); w[x]=min(w.get(x,9),float(f[0]))
fu=[s for s in pos if typ[s].startswith('URAM') and s not in usedU]
R=[]
for u,v in pe.items():
    X=[pos[s][0] for s in v];Y=[pos[s][1] for s in v];p=(S.median(X),S.median(Y));reg=C.Counter(cr[s] for s in v).most_common(1)[0][0]
    d=S.mean(abs(pos[s][0]-p[0])+abs(pos[s][1]-p[1]) for s in uu[u]); nf=min(abs(pos[s][0]-p[0])+abs(pos[s][1]-p[1]) for s in fu)
    R.append(dict(u=u,w=w[u],reg=reg,col=int(reg[1:].split('Y')[0]),d=d,nf=nf,x=p[0]))
print('by PE-centre column of clock regions: arrays, median/worst slack, median own-URAM distance, median nearest FREE URAM distance')
for c in range(6):
    v=[r for r in R if r['col']==c]
    if v: print(' X%d %3d  %+.3f %+.3f  own %5.0f  nearest free %5.0f'%(c,len(v),S.median(r['w'] for r in v),min(r['w'] for r in v),S.median(r['d'] for r in v),S.median(r['nf'] for r in v)))
core=[r for r in R if r['w']>-1.0]
print('excluding the 6 outliers: X0 arrays vs rest')
a=[r['w'] for r in core if r['col']==0]; b=[r['w'] for r in core if r['col']!=0]
print('  X0 n=%d median %+.3f | rest n=%d median %+.3f'%(len(a),S.median(a),len(b),S.median(b)))
print('worst 12: u slack region ownURAMdist nearestFreeURAM')
for r in sorted(R,key=lambda r:r['w'])[:12]: print(' %3d %+.3f %-5s %5.0f %5.0f'%(r['u'],r['w'],r['reg'],r['d'],r['nf']))
print('arrays whose nearest free URAM is closer than their own URAMs: %d of %d'%(sum(r['nf']<r['d'] for r in R),len(R)))

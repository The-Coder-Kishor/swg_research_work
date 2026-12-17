import gzip,re,sys,json,collections as C,statistics as S
od=sys.argv[1]
pos={};cr={};typ={}
for l in gzip.open(od+'/sites.txt.gz','rt'):
    f=l.split(); pos[f[0]]=(int(f[2]),int(f[3])); cr[f[0]]=f[4]; typ[f[0]]=f[1]
uu=C.defaultdict(set); used=set(); pe=C.defaultdict(list)
for l in gzip.open(od+'/cells.txt.gz','rt'):
    f=l.split()
    if len(f)<4 or f[3] not in pos: continue
    used.add(f[3]); u=int(f[0])
    if f[2].startswith('URAM'): uu[u].add(f[3])
    if 'chain/g[' in f[1] and typ[f[3]].startswith('SLICE'): pe[u].append(pos[f[3]])
fo=set()
for l in open(od+'/foreign.txt'):
    a=l.split(); fo.add(a[0])
    if a[0] in pos: used.add(a[0])
w={}
for l in gzip.open(od+'/paths.txt.gz','rt'):
    f=l.split(); m=re.search(r'units\[(\d+)\]\.u/arr/chain',f[7])
    if m and '/arr/chain' in f[6]: x=int(m.group(1)); w[x]=min(w.get(x,9),float(f[0]))
ur=[s for s in pos if typ[s].startswith('URAM')]; br=[s for s in pos if typ[s].startswith('RAMB36')]; sl=[s for s in pos if typ[s].startswith('SLICE')]
print('URAM sites %d used %d; RAMB36 sites %d with a RAMB36 placed %d (RAMB18 halves not counted)'%(len(ur),sum(s in used for s in ur),len(br),sum(s in used for s in br)))
col=C.defaultdict(list)
for s in ur: col[pos[s][0]].append(s)
print('URAM column: sites used free | arrays | median/worst slack of arrays on it')
a2c={u:C.Counter(pos[s][0] for s in v).most_common(1)[0][0] for u,v in uu.items()}
for c in sorted(col):
    A=[u for u,x in a2c.items() if x==c]; ws=[w.get(u,0) for u in A]
    print(' x=%5d %3d %3d %3d | %3d | %s'%(c,len(col[c]),sum(s in used for s in col[c]),sum(s not in used for s in col[c]),len(A),('%+.3f %+.3f'%(S.median(ws),min(ws))) if ws else '-'))
print('URAM by clock region: sites used | slices free% | arrays whose PE centre is here, median/worst slack')
ct={u:(S.median(a for a,b in v),S.median(b for a,b in v)) for u,v in pe.items()}
sr=C.defaultdict(list)
for s in sl: sr[cr[s]].append(s)
urr=C.defaultdict(list)
for s in ur: urr[cr[s]].append(s)
def nearest(p):
    return min(sr,key=lambda r:min(abs(pos[s][0]-p[0])+abs(pos[s][1]-p[1]) for s in sr[r][::40]))
ar=C.defaultdict(list)
for u,p in ct.items(): ar[nearest(p)].append(u)
for r in sorted(sr,key=lambda k:(-int(k.split('Y')[1]),int(k[1:].split('Y')[0]))):
    if not ar[r] and not urr[r]: continue
    v=[w.get(u,0) for u in ar[r]]
    print(' %-5s URAM %3d/%3d free slices %5.1f%% arrays %2d %s'%(r,sum(s in used for s in urr[r]),len(urr[r]),100*sum(s not in used for s in sr[r])/len(sr[r]),len(v),('%+.3f %+.3f'%(S.median(v),min(v))) if v else ''))
print('crowding around each array own URAM: used URAMs within +-R rows in same column vs PE slack')
def corr(x,y):
    mx,my=S.mean(x),S.mean(y);a=sum((p-mx)*(q-my) for p,q in zip(x,y));b=(sum((p-mx)**2 for p in x)*sum((q-my)**2 for q in y))**.5
    return a/b if b else 0
def rk(v):
    o=sorted(range(len(v)),key=lambda i:v[i]);r=[0]*len(v)
    for k,i in enumerate(o):r[i]=k
    return r
U=sorted(uu); ws=[w.get(u,0) for u in U]
for R in (24,48,96):
    n=[]
    for u in U:
        c=a2c[u]; y=S.mean(pos[s][1] for s in uu[u] if pos[s][0]==c)
        n.append(sum(1 for s in col[c] if s in used and abs(pos[s][1]-y)<=R and s not in uu[u]))
    g=C.defaultdict(list)
    for a,b in zip(n,ws): g[min(a//4*4,40)].append(b)
    print(' R=%3d spearman %+.2f ; bins(neighbours:n,median):'%(R,corr(rk(n),rk(ws))),{k:(len(v),round(S.median(v),3)) for k,v in sorted(g.items())})
print('six outliers: u slack col URAM_y neighbours(R=48) nearestFreeURAMdist nearestFreeRAMB36dist')
fu=[s for s in ur if s not in used]; fb=[s for s in br if s not in used]
for u in (43,45,44,41,30,31):
    p=ct[u]; c=a2c[u]; y=S.mean(pos[s][1] for s in uu[u] if pos[s][0]==c)
    print(' %3d %+.3f x=%d y=%.0f n=%d freeURAM %d freeBRAM %d'%(u,w[u],c,y,sum(1 for s in col[c] if s in used and abs(pos[s][1]-y)<=48 and s not in uu[u]),min(abs(pos[s][0]-p[0])+abs(pos[s][1]-p[1]) for s in fu),min(abs(pos[s][0]-p[0])+abs(pos[s][1]-p[1]) for s in fb)))

import gzip,re,sys,json,collections as C,statistics as S
od=sys.argv[1]
pos={};cr={};typ={}
for l in gzip.open(od+'/sites.txt.gz','rt'):
    f=l.split(); pos[f[0]]=(int(f[2]),int(f[3])); cr[f[0]]=f[4]; typ[f[0]]=f[1]
slices=[s for s in pos if typ[s].startswith('SLICE')]
own=C.defaultdict(set); pesite=C.defaultdict(set)
for l in gzip.open(od+'/cells.txt.gz','rt'):
    f=l.split()
    if len(f)>=4 and f[3] in pos and typ[f[3]].startswith('SLICE'):
        own[f[3]].add(int(f[0]))
        if 'chain/g[' in f[1]: pesite[int(f[0])].add(f[3])
fo={}
for l in open(od+'/foreign.txt'):
    a=l.split()
    if a[0] in pos and typ[a[0]].startswith('SLICE'): fo[a[0]]=int(a[1])
used=set(own)|set(fo)
print('slices %d used %d (%.1f%%); shared by 2+ arrays %d (%.1f%% of array slices); array+nonarray shared %d'%(len(slices),len(used),100*len(used)/len(slices),sum(len(v)>1 for v in own.values()),100*sum(len(v)>1 for v in own.values())/len(own),sum(1 for s in own if s in fo)))
print('nonarray-only slices %d'%sum(1 for s in fo if s not in own))
print('clock region: slices, used%, nonarray-only%, arrays present')
reg=C.defaultdict(list)
for s in slices: reg[cr[s]].append(s)
for r in sorted(reg,key=lambda k:(-int(k.split('Y')[1]),int(k[1:].split('Y')[0]))):
    v=reg[r]; a=set()
    for s in v: a|=own.get(s,set())
    print('%-6s %6d %5.1f %5.1f %3d'%(r,len(v),100*sum(s in used for s in v)/len(v),100*sum(s in fo and s not in own for s in v)/len(v),len(a)))
R={r['u']:r for r in json.load(open(od+'/per_array.json'))}
# local pressure in each array's box
def box(u):
    p=[pos[s] for s in pesite[u]]; X=sorted(a for a,b in p);Y=sorted(b for a,b in p); n=len(p); return X[int(.05*n)],X[int(.95*n)],Y[int(.05*n)],Y[int(.95*n)]
rows=[]
byx=C.defaultdict(list)
for s in slices: byx[pos[s][0]//50].append(s)
for u,r in R.items():
    x0,x1,y0,y1=box(u); inb=[s for k in range(x0//50,x1//50+1) for s in byx[k] if x0<=pos[s][0]<=x1 and y0<=pos[s][1]<=y1]
    t=len(inb) or 1; mine=sum(s in pesite[u] for s in inb); na=sum(s in fo for s in inb); free=sum(s not in used for s in inb); others=len({a for s in inb for a in own.get(s,())})-1
    rows.append((r['w'],u,100*mine/t,100*na/t,100*free/t,others,r['ud'],r['pemax']))
def corr(x,y):
    mx,my=S.mean(x),S.mean(y);a=sum((p-mx)*(q-my) for p,q in zip(x,y));b=(sum((p-mx)**2 for p in x)*sum((q-my)**2 for q in y))**.5
    return a/b if b else 0
def rk(v):
    o=sorted(range(len(v)),key=lambda i:v[i]);r=[0]*len(v)
    for k,i in enumerate(o):r[i]=k
    return r
w=[x[0] for x in rows]
for n,i in (('own share of box%',2),('nonarray in box%',3),('free in box%',4),('other arrays in box',5),('URAM dist',6)):
    v=[x[i] for x in rows]; print('%-22s med %6.1f min %6.1f max %6.1f spearman(slack) %+.2f'%(n,S.median(v),min(v),max(v),corr(rk(v),rk(w))))
rest=[x for x in rows if x[7]<1000]
print('excluding outlier PEs (%d arrays):'%len(rest))
for n,i in (('nonarray',3),('free',4),('others',5),('URAM dist',6)):
    print('  %-10s spearman %+.2f'%(n,corr(rk([x[i] for x in rest]),rk([x[0] for x in rest]))))
print('URAM distance bins -> arrays, median/worst slack')
for lo,hi in ((0,150),(150,300),(300,500),(500,700),(700,1000)):
    v=[x[0] for x in rest if lo<=x[6]<hi]
    if v: print('  %4d-%4d %3d  %+.3f  %+.3f'%(lo,hi,len(v),S.median(v),min(v)))
print('worst arrays: slack u own% nonarray% free% others uram pemax')
for x in sorted(rows)[:8]: print(' %.3f %3d %5.1f %5.1f %5.1f %3d %6.1f %5d'%x)

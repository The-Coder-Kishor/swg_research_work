import gzip,re,sys,collections as C,statistics as S
od=sys.argv[1]; slack_file=sys.argv[2] if len(sys.argv)>2 else None
pos={}; crow={}
for l in gzip.open(od+'/sites.txt.gz','rt'):
    f=l.split(); pos[f[0]]=(int(f[2]),int(f[3])); crow[f[0]]=int(f[4].split('Y')[1])
pe=C.defaultdict(lambda:C.defaultdict(set)); ur=C.defaultdict(set); other=C.defaultdict(set); refs=C.Counter()
for l in gzip.open(od+'/cells.txt.gz','rt'):
    f=l.split()
    if len(f)<4: continue
    u,rel,r,loc=int(f[0]),f[1],f[2],f[3]
    if loc not in pos: continue
    if r.startswith('URAM'): ur[u].add(loc); continue
    m=re.search(r'chain/g\[(\d+)\]',rel)
    if m: pe[u][int(m.group(1))].add(loc)
    else: other[u].add(loc)
w={};n=C.Counter()
if slack_file is None:
    for l in gzip.open(od+'/paths.txt.gz','rt'):
        f=l.split(); a,b=f[6],f[7]
        m=re.search(r'units\[(\d+)\]\.u/arr/chain',b)
        if m and '/arr/chain' in a:
            u=int(m.group(1)); s=float(f[0]); w[u]=min(w.get(u,9),s); n[u]+=1
else:
    for l in open(slack_file):
        f=l.split(); w[int(f[0])]=float(f[2]); n[int(f[0])]=int(f[6])
def pct(v,p): v=sorted(v); return v[min(len(v)-1,int(p*len(v)))]
def corr(x,y):
    mx,my=S.mean(x),S.mean(y); a=sum((p-mx)*(q-my) for p,q in zip(x,y)); b=(sum((p-mx)**2 for p in x)*sum((q-my)**2 for q in y))**.5
    return a/b if b else 0
def rank(v):
    o=sorted(range(len(v)),key=lambda i:v[i]); r=[0]*len(v)
    for k,i in enumerate(o): r[i]=k
    return r
R=[]
for u in sorted(pe):
    sites=[s for g in pe[u].values() for s in g]; xs=[pos[s][0] for s in sites]; ys=[pos[s][1] for s in sites]
    cx,cy=S.median(xs),S.median(ys)
    spreadx=pct(xs,.95)-pct(xs,.05); spready=pct(ys,.95)-pct(ys,.05)
    pew=[]; cent={}
    for g,ss in pe[u].items():
        X=[pos[s][0] for s in ss];Y=[pos[s][1] for s in ss]; pew.append((max(X)-min(X))+(max(Y)-min(Y))); cent[g]=(S.median(X),S.median(Y))
    gs=sorted(cent); hop=[abs(cent[a][0]-cent[b][0])+abs(cent[a][1]-cent[b][1]) for a,b in zip(gs,gs[1:])]
    U=[pos[s] for s in ur[u]]
    ud=S.mean(abs(a-cx)+abs(b-cy) for a,b in U) if U else -1
    ux=S.mean(a for a,b in U) if U else -1
    slr=len({0 if crow[s]<4 else 1 for s in sites})
    R.append(dict(u=u,w=w.get(u,0.0),n=n[u],sx=spreadx,sy=spready,area=spreadx*spready,pemax=max(pew),pemed=S.median(pew),hop=max(hop) if hop else 0,ud=ud,ux=ux,nu=len(U),slr=slr,cx=cx,cy=cy,sites=len(set(sites))))
print('arrays',len(R),'URAM/array',C.Counter(r['nu'] for r in R),'arrays spanning 2 SLRs',sum(r['slr']>1 for r in R))
ws=[r['w'] for r in R]; print('worst slack: min %.3f med %.3f max %.3f; arrays failing %d'%(min(ws),S.median(ws),max(ws),sum(x<0 for x in ws)))
for k,l in (('sx','PE X spread p5-95'),('sy','PE Y spread'),('area','spread area'),('pemax','largest single-PE HPWL'),('pemed','median PE HPWL'),('hop','largest PE-to-PE hop'),('ud','mean URAM-to-PE-centre'),('sites','slices used')):
    v=[r[k] for r in R]; print('%-26s med %8.1f p90 %8.1f max %8.1f | pearson(slack) %+.2f spearman %+.2f'%(l,S.median(v),pct(v,.9),max(v),corr(v,ws),corr(rank(v),rank(ws))))
R.sort(key=lambda r:r['w']); print('worst 12 / best 6: unit slack nfail sx sy pemax hop URAMdist cx cy slrs')
for r in R[:12]+R[-6:]: print('%4d %7.3f %5d %5d %5d %5d %5.0f %7.1f %6.0f %6.0f %d'%(r['u'],r['w'],r['n'],r['sx'],r['sy'],r['pemax'],r['hop'],r['ud'],r['cx'],r['cy'],r['slr']))
import json; json.dump(R,open(od+'/per_array.json','w'))

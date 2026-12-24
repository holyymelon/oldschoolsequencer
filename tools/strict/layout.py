#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# layout.py DIR: a better order for src/module.cfg's `first =` (the render's hot routines side by side: the FM-1's flash cache
# is 32 KB, and which routines share its lines moves the load by 10 % either way).
#   DIR     a build's files (oldschool-module_02200000.syms, oldschool.fwsc...) and its traces, Q<script>.bin: which 16-byte
#           pieces of flash the render and the main loop touch, in order (see tools/strict/README.md: Layout)
#   SEED, LIM (seconds): the search's; START: an order to go on from (it has all that CUR has). It prints each better order as it comes; TOP is the last.
# Every symbol's new address is worked out to the byte, so the answer holds for this code only: change the code, trace again.
import re,random,subprocess,numpy as np,os,sys,time
BASE=0x02015200
T=['SONG_50_TECHNO','SONG_50_HOUSE','SONG_50_BREAKS','SONG_50_IDM','SONG_50_DOWNTEMPO','SONG_50_GARAGE','RUN','SONG_50_TECHNO_1']
def load(d):
    S={}
    for ln in open(f'{d}/oldschool-module_02200000.syms'):
        m=re.match(r'([0-9a-f]{8}) (.{7}) (\S+)\s+([0-9a-f]{8})\s*(\S*)',ln)
        if m and m[3]=='.text' and int(m[4],16)>0 and m[5]!='.text': S.setdefault(int(m[1],16)-0x02200000,(int(m[4],16),m[5]))
    L=[]; end=0
    for a in sorted(S):
        z,n=S[a]
        if a>=end: L.append([a,z,n]); end=a+z
    return L
D=sys.argv[1]
OLD=load(D); N=len(OLD)
slot=[(OLD[i+1][0] if i+1<N else OLD[i][0]+OLD[i][1])-OLD[i][0] for i in range(N)]
A0=OLD[0][0]; idx={}
for i,(a,z,n) in enumerate(OLD): idx.setdefault(n,i)
total=(OLD[-1][0]+OLD[-1][1])//16+2
sym_at=np.zeros(total,int); off=np.zeros(total,int); 
import bisect
starts=[o[0] for o in OLD]
B=BASE%16
for l in range(total):                       # the flash line l: module bytes l*64-B .. ; the symbol with most of it
    a=l*16-B; best=-1
    i=max(0,bisect.bisect_right(starts,a)-1)
    while i<N and starts[i]<a+16:
        c=min(starts[i]+OLD[i][1],a+16)-max(starts[i],a)
        if c>best: best=c; sym_at[l]=i; off[l]=max(a,starts[i])-starts[i]+max(0,c)//2
        i+=1
OL0=(BASE//16)&65535
TABLE_ALIGN=4
def place(front):
    """the address of each symbol with these first, the rest in the old order less the old front"""
    f=[idx['hb_module']]+[idx[n] for n in front]; fs=set(f)
    order=f+[i for i in REST if i not in fs]
    pos=np.zeros(N,int); p=A0
    for i in order:
        pos[i]=p; p+=slot[i]
    return pos
def lmap(pos):
    m=np.arange(65536,dtype=np.uint16)
    new=((BASE+pos[sym_at]+off)//16)&65535
    for l in range(total): m[(OL0+l)&65535]=new[l]
    return m
def sims(maps,traces=T,tag='x'):
    f=f'{D}/maps-{tag}.bin'; open(f,'wb').write(b''.join(m.tobytes() for m in maps)); out=[]
    for i in range(0,len(traces),2):
        ps=[subprocess.Popen([os.path.join(D,'layout_sim'),f'{D}/Q{t}.bin',f],stdout=subprocess.PIPE,text=True) for t in traces[i:i+2]]
        out+=[[list(map(int,l.split())) for l in p.communicate()[0].splitlines()] for p in ps]
    return np.array(out,float)          # trace, map, (misses, p95, worst)
CUR=re.search(r'^first = (.*)$',open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'../../src/module.cfg')).read(),re.M)[1].split()
REST=[i for i in range(N) if OLD[i][2] not in CUR]            # (CUR's always stay pinned: their place in the link's own order cannot be read from this build)
import collections
SEED=int(os.environ.get('SEED','7')); LIM=float(os.environ.get('LIM','1500'))
use=collections.Counter()
for t in T:
    c=np.bincount(np.fromfile(f'{D}/Q{t}.bin',np.uint16),minlength=65536)
    for l in range(total):
        if c[(OL0+l)&65535]>300: use[sym_at[l]]+=1
hot=[OLD[i][2] for i,_ in use.most_common(70)]
cnt=collections.Counter(o[2] for o in OLD); hot=[n for n in hot if cnt[n]==1 and n!='hb_module' and n[0]!='.']
def score(cs):
    q=sims([lmap(place(c)) for c in cs],tag=str(SEED)); m=(q[:,:,0]/165+q[:,:,1])/2
    return m.mean(0)+0.3*m.max(0), m
if __name__=='__main__':
    print('hot',len(hot),hot)
    s,_=score([CUR]); print('now',s[0],flush=True)
    r=random.Random(SEED); cur=os.environ.get('START','').split() or CUR[:]; best=score([cur])[0][0]; top=(best,cur); t0=time.time(); it=0
    while time.time()-t0<LIM:
        cs=[]
        for _ in range(8):
            c=cur[:]
            for _ in range(r.choice((1,1,2))):
                m=r.random()
                if m<.4: x=c.pop(r.randrange(len(c))); c.insert(r.randrange(len(c)+1),x)
                elif m<.55: i,j=r.sample(range(len(c)),2); c[i],c[j]=c[j],c[i]
                elif m<.85:
                    o=[e for e in hot if e not in c]
                    if o and len(c)<40: c.insert(r.randrange(len(c)+1),r.choice(o))
                else:                          # (only what the search added: where the linker puts one of CUR's back is not known)
                    o=[e for e in c if e not in CUR]
                    if o: c.remove(r.choice(o))
            cs.append(c)
        s,_=score(cs); i=int(s.argmin()); it+=1; tmp=5*(1-(time.time()-t0)/LIM)
        if s[i]<best+r.random()*tmp:
            best=s[i]; cur=cs[i]
            if best<top[0]: top=(best,cur); print(it,round(best,1),' '.join(cur),flush=True)
    s,m=score([CUR,top[1]]); print('TOP',round(top[0],1),' '.join(top[1])); print(m.round())

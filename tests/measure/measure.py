"""measure.py tag:latency[:ext[:dir]] ...  -> per-split table. Works on processed samples, never on RMS alone."""
import numpy as np,json,sys
from concurrent.futures import ThreadPoolExecutor
M=json.load(open('corpus/manifest.json')); F=480; A55=10**(-55/20)
def fr(x): n=len(x)//F; return x[:n*F].reshape(n,F)
def runs(b):
    d=np.diff(np.r_[0,b.astype(int),0]); return list(zip(np.where(d==1)[0],np.where(d==-1)[0]))
def one(m,tag,lat):
    y=np.fromfile(f'out/{tag}/{m["name"]}.f32',np.float32); y=np.r_[y[lat:],np.zeros(min(lat,len(y)),np.float32)]
    n=len(y)//F - (lat+F-1)//F - 1   # frames that were really rendered
    pk=np.abs(fr(y)).max(1)[:n]; r=dict(scene=m['scene'],split=m['split'])
    if m['scene']=='noise':
        pk=pk[20:]; r.update(kind=m['kind'],level=m['level'],loud=(pk>A55).mean()*100,nz=(pk>0).mean()*100,op=len(runs(pk>A55)),max=20*np.log10(pk.max()+1e-9),sec=len(pk)/100); return r
    c=np.fromfile(f'corpus/{m["name"]}.ref',np.float32); x=np.fromfile(f'corpus/{m["name"]}.f32',np.float32)
    ce=np.sqrt((fr(c)**2).mean(1))[:n]; ye=np.sqrt((fr(y)**2).mean(1))[:n]; ref=np.percentile(ce[ce>1e-6],95)
    act=ce>ref*10**(-30/20)      # speech frames, down to 30 dB below the loud syllables
    strong=ce>ref*10**(-20/20)
    # Only sustained speech counts. A lone lip smack or mouth click is not a word.
    z=strong.copy()
    for i,j in runs(~z):
        if j-i<=5: z[i:j]=True
    for i,j in runs(z):
        if strong[i:j].sum()<10: z[i:j]=False
    strong&=z; act&=np.convolve(z,np.ones(21),'same')>0
    g=np.median(ye[strong]/ce[strong])+1e-12   # loudness match
    drop=ye<ce*g*10**(-20/20)    # more than 20 dB missing after matching
    r.update(style=m['style'],noise=m['noise'],nl=m.get('nlevel',0),drop=(drop&act).sum()/act.sum()*100,dropS=(drop&strong).sum()/strong.sum()*100)
    # onsets / endings of the two phrases: first / last 60 ms of real speech
    on=[];off=[];tail=[]
    for a,b in(m['first'],m['second']):
        a//=F;b//=F; v=np.where(strong[a:b])[0]+a
        if len(v)<5: continue
        on.append(drop[v[:6]].mean()*100); off.append(drop[v[-6:]].mean()*100)
        z=pk[v[-1]+1:v[-1]+1+240]; w=np.where(z>0)[0]; nzr=runs(z==0); tail.append(next((s for s,e in nzr if e-s>=20),240)*10)
    r.update(on=np.mean(on),off=np.mean(off),tail=np.mean(tail))
    # pauses: >300 ms from any audible speech
    sp=np.convolve(ce>max(ref*10**(-45/20),1e-6),np.ones(61),'same')>0 if m['style']!='x' else 0
    q=~sp; q[:20]=False
    r.update(ploud=(pk[q]>A55).mean()*100 if q.any() else np.nan,pnz=(pk[q]>0).mean()*100 if q.any() else np.nan)
    # noise residual while speaking: matched log-spectral error against the clean voice, and frame level pumping
    k=min(n*F,len(c)); W=np.hanning(1024); 
    def S(z): f=np.lib.stride_tricks.sliding_window_view(z[:k],1024)[::480]*W; return np.abs(np.fft.rfft(f))**2
    Y,C=S(y),S(c); e=C.sum(1); sel=e>np.percentile(e,95)*1e-3
    B=[2,6,12,20,32,50,80,130,200]; yb=np.stack([Y[:,B[i]:B[i+1]].sum(1) for i in range(8)],1)[sel]; cb=np.stack([C[:,B[i]:B[i+1]].sum(1) for i in range(8)],1)[sel]
    eq=np.median(yb/(cb+1e-14),0); ex=10*np.log10((yb+1e-10)/(cb*eq+1e-10)); r.update(bleed=np.clip(ex[:,5:],0,None).mean(),lsd=np.sqrt((ex**2).mean()))
    lr=20*np.log10((ye[strong]+1e-9)/(ce[strong]*g)); r['pump']=lr.std()
    return r
def agg(R,keys): return '  '.join(f'{k} {np.nanmean([r[k] for r in R]):6.2f}' for k in keys)
if __name__=='__main__':
    sp=sys.argv[1].split(',')
    tags=sys.argv[2:]
    for t in tags:
        tag,lat=t.split(':')
        import os
        mm=[m for m in M if m['split'] in sp and os.path.exists(f'out/{tag}/{m["name"]}.f32')]
        with ThreadPoolExecutor(8) as ex: R=list(ex.map(lambda m:one(m,tag,int(lat)),mm))
        json.dump(R,open(f'out/{tag}.{"_".join(sp)}.json','w'),default=float)
        print(f'=== {tag} ({",".join(sp)})')
        N=[r for r in R if r['scene']=='noise']
        for k in['typing','gaming','gaming2','typing_rec','mouse','knock','thump']:
            q=[r for r in N if r['kind']==k]
            if q: print(f'  noise {k:10s} n={len(q):3d} >-55dB% {agg(q,["loud","nz","max"])}  false-open/min {60*sum(r["op"] for r in q)/sum(r["sec"] for r in q):6.1f}')
        for st in['soft','normal','loud','whisper']:
            for nz in(0,1):
                q=[r for r in R if r['scene']=='speech' and r['style']==st and (r['noise']!='none')==nz]
                if q: print(f'  {st:7s} {"+noise" if nz else "clean ":6s} n={len(q):3d} {agg(q,["drop","dropS","on","off","tail","ploud","pnz","bleed","lsd","pump"])}')

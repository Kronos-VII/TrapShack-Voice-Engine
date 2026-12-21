"""Builds tune / held-out scenes. No speaker, key switch or ESC-50 fold is shared between splits."""
import numpy as np, soundfile as sf, glob, os, json, sys
from scipy.signal import resample_poly, butter, sosfilt, fftconvolve
from math import gcd
SR=48000; D='dl'; OUT=os.environ.get('TVE_CORPUS','corpus'); os.makedirs(OUT,exist_ok=True)
rng=np.random.default_rng(20261221)
def load(p):
    x,r=sf.read(p,dtype='float32',always_2d=True); x=x.mean(1)
    if r!=SR: g=gcd(SR,r); x=resample_poly(x,SR//g,r//g)
    return x.astype(np.float32)
db=lambda v:20*np.log10(max(v,1e-9)); amp=lambda d:10**(d/20)
spk={'tune':['p001','p002','p004','p006'],'held':['p010','p014','p020','p033','p047','p061','p075','p090']}
kb=sorted(os.path.basename(p) for p in glob.glob(D+'/kbsim/*/src/assets/audio/*'))
kbs={'tune':kb[:5],'held':kb[5:]}
root=glob.glob(D+'/kbsim/*/src/assets/audio')[0]
esc={s:{c:[] for c in('30','31','32')} for s in('tune','held')}
for p in sorted(glob.glob(D+'/esc/*.wav')):
    n=os.path.basename(p)[:-4].split('-'); esc['tune' if n[0] in '12' else 'held'][n[3]].append(p)
def keys(sw,rate,dur,burst):
    pr=[load(p) for p in sorted(glob.glob(f'{root}/{sw}/press/*'))]; rl=[load(p) for p in sorted(glob.glob(f'{root}/{sw}/release/*'))]
    y=np.zeros(int(dur*SR)+SR,np.float32); t=.05
    while t<dur-.3:
        a=pr[rng.integers(len(pr))]*amp(rng.uniform(-6,3)); i=int(t*SR); y[i:i+len(a)]+=a
        b=rl[rng.integers(len(rl))]*amp(rng.uniform(-6,0)); i=int((t+rng.uniform(.05,.12))*SR); y[i:i+len(b)]+=b
        t+=rng.exponential(.5/rate)+.5/rate
        if burst and rng.random()<.08: t+=rng.uniform(.3,.9)
    return y[:int(dur*SR)]
def thump(dur):
    y=np.zeros(int(dur*SR),np.float32); t=.3
    while t<dur-.6:
        n=int(.35*SR); k=np.arange(n)/SR; f=rng.uniform(45,140)
        a=np.sin(2*np.pi*f*k)*np.exp(-k/rng.uniform(.03,.08))+.4*np.sin(2*np.pi*f*2.7*k)*np.exp(-k/.02)+.25*rng.standard_normal(n)*np.exp(-k/.004)
        i=int(t*SR); y[i:i+n]+=a; t+=rng.uniform(.35,1.1)
    return y
def pk(x,d): return x*amp(d)/max(np.abs(x).max(),1e-9)
def active(x):
    n=len(x)//480; e=np.sqrt((x[:n*480].reshape(n,480)**2).mean(1)+1e-20); return e
def speech(p,maxs=16):
    x=load(p); sos=butter(2,60,'high',fs=SR,output='sos'); x=sosfilt(sos,x).astype(np.float32)
    e=active(x); ref=np.percentile(e,95); v=np.where(e>ref*amp(-32))[0]; x=x[max(0,v[0]-20)*480:(v[-1]+20)*480]
    return x[:maxs*SR]
def rmsact(x):
    e=active(x); ref=np.percentile(e,95); return np.sqrt((e[e>ref*amp(-25)]**2).mean())
def mic(x,kind):
    if kind=='dynamic': s=butter(2,[70,13000],'band',fs=SR,output='sos')
    elif kind=='headset': s=butter(2,[140,7500],'band',fs=SR,output='sos')
    elif kind=='usb': s=butter(1,[90,16000],'band',fs=SR,output='sos')
    else: s=None
    y=x if s is None else sosfilt(s,x)
    if kind=='condenser':
        n=int(.25*SR); r=np.random.default_rng(5).standard_normal(n)*np.exp(-np.arange(n)/SR/.05)*.012; r[0]=1; y=fftconvolve(y,r)[:len(x)]
    return y
FLOOR={'dynamic':-78,'headset':-62,'usb':-60,'condenser':-68}
def room(n,kind):
    w=rng.standard_normal(n); w=sosfilt(butter(1,3000,fs=SR,output='sos'),w); w*=amp(FLOOR[kind])/np.sqrt((w**2).mean()); 
    if kind=='usb': w=w+amp(-66)*np.sin(2*np.pi*60*np.arange(n)/SR)
    return w
man=[]; mics=['dynamic','headset','usb','condenser']; k=0
def save(name,mix,clean,**m):
    global k; mk=mics[k%4]; k+=1
    y=mic(mix,mk)+room(len(mix),mk); c=mic(clean,mk) if clean is not None else np.zeros(len(mix))
    y=np.clip(y,-1,1).astype(np.float32); y.tofile(f'{OUT}/{name}.f32'); c.astype(np.float32).tofile(f'{OUT}/{name}.ref')
    man.append(dict(name=name,mic=mk,**m))
def noises(split):
    for i,s in enumerate(kbs[split]):
        yield f'typing_{s}','typing',keys(s,7,12,True); yield f'gaming_{s}','gaming',keys(s,13,12,False)
    for c,l in(('32','typing_rec'),('31','mouse'),('30','knock')):
        for p in esc[split][c]: yield f'{l}_{os.path.basename(p)[:-4]}',l,load(p)
    for i in range(3 if split=='tune' else 5): yield f'thump_{i}','thump',thump(10)
for split in('tune','held'):
    N=list(noises(split))
    for n,l,x in N:
        for lv in(-36,-24,-12): save(f'{split}_N_{n}_{-lv}',pk(x,lv),None,split=split,scene='noise',kind=l,level=lv)
    mixn=[z for z in N if z[1]!='thump'] ; q=0
    for s in spk[split]:
        parts={'normal':(f'{s}_rainbow_01_regular',-26),'soft':(f'{s}_sentences_01_regular',-42),'loud':(f'{s}_sentences_02_loud',-15),'whisper':(f'{s}_rainbow_03_whisper',-42)}
        for sty,(f,lv) in parts.items():
            p=f'{D}/ears/{f}.wav'
            if not os.path.exists(p): print('missing',p); continue
            x=speech(p); x=x*amp(lv)/rmsact(x); x=np.clip(x,-1,1)
            # Two phrases with a long pause; noise runs through everything in the noisy versions.
            h=len(x); gap=np.zeros(int(2.5*SR)); c=np.concatenate([np.zeros(SR),x,gap,x[:min(h,5*SR)],gap])
            m=dict(split=split,scene='speech',style=sty,speaker=s,file=f,first=[SR,SR+h],second=[SR+h+len(gap),len(c)-len(gap)])
            save(f'{split}_S_{s}_{sty}_clean',c,c,noise='none',**m)
            for nl in(-30,-18):
                l=('typing','gaming','typing_rec','mouse','knock')[q%5]; q+=1
                cand=[z for z in mixn if z[1]==l]; z=cand[rng.integers(len(cand))]
                nx=pk(np.tile(z[2],int(np.ceil(len(c)/len(z[2]))))[:len(c)],nl)
                save(f'{split}_S_{s}_{sty}_{l}{-nl}',c+nx,c,noise=l,nlevel=nl,src=z[0],**m)
# Half of the original held-out set was looked at while tuning, so it is development data. 'held' and 'held2' were not.
DEV=['p010','p014','p020','p033','cream','holypanda','mxblack','mxblue','topre']
for m in man:
    if m['split']!='held': continue
    t=m['name']+' '+m.get('src','')
    if any(d in t for d in DEV) or '_3-' in t or 'thump_0' in t or 'thump_1' in t: m['split']='dev'
# Rapid gaming keys: dev2 shaped the denoiser-agreement rule, held2 checked it once.
def rapid(split,boards,seed,per):
    global rng
    rng=np.random.default_rng(seed); j=0
    for s in boards:
        for rate in(9,13,18):
            x=keys(s,rate,15,False)
            for lv in(-30,-20,-12):
                for q in range(per):
                    mk=mics[(j+2*q+(j//12 if per==1 else 0))%4]; n=f'{split}_G_{s}_{rate}_{-lv}_{mk}'
                    y=np.clip(mic(pk(x,lv),mk)+room(len(x),mk),-1,1).astype(np.float32); y.tofile(f'{OUT}/{n}.f32')
                    man.append(dict(name=n,mic=mk,split=split,scene='noise',kind='gaming2',level=lv))
                j+=1
rapid('dev2',kbs['tune']+['cream','holypanda','mxblack','mxblue','topre'],77,1)
rapid('held2',['mxbrown','redink','turquoise'],4242,2)
json.dump(man,open(OUT+'/manifest.json','w'),indent=0)
print(len(man),'scenes',{s:kbs[s] for s in kbs}, sum(os.path.getsize(f'{OUT}/{m["name"]}.f32') for m in man)/4/SR/60,'min')

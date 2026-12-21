"""Many people on many mics, in one realistic session each: mic setup, a phone, another person, clicks, then every way of talking.
  wide.py make             24 speakers from dl/ears2 x 5 of 10 mic profiles -> wide/
  wide.py measure tag ...  worst cases by mic and speaker. SPLIT=tune|held. Render with tve_render setup=1."""
import sys,os,json,numpy as np,collections
from concurrent.futures import ProcessPoolExecutor
here=os.path.dirname(os.path.abspath(__file__))
src=open(os.path.join(here,'corpus.py')).read(); exec(src[:src.index("man=[]; mics=")])
O='wide'; F=480; LAT=1536
B=lambda n,f,t='band':butter(n,f,t,fs=SR,output='sos')
# name: (band, room echo gain, echo seconds, noise floor dBFS, normal speech dBFS, extra)
# Echo gain and time put the room about 0 dB (laptop, echoey) to 4 dB (webcam) above the direct voice.
MICS={'dynamic':([70,13000],0,0,-78,-26,''),'cheap':([300,5000],0,0,-58,-26,''),'headset':([140,7500],0,0,-62,-24,''),'usb':([90,16000],.004,.08,-60,-28,'hum'),
 'laptop':([220,8000],.02,.10,-58,-32,'fan'),'webcam':([150,9000],.025,.16,-56,-34,'fan'),'echoey':([60,18000],.0145,.20,-66,-28,''),'lowgain':([70,14000],0,0,-82,-46,''),'hot':([80,14000],0,0,-60,-14,''),'boomy':([50,14000],0,0,-70,-24,'boom')}
SEG=['warm','phone','person','clicks','normal','high','shout','after','soft','over','phone2']
def level(x,d): return x*amp(d)/rmsact(x)
def echo(x,g,t,seed):
    if g==0: return x
    n=int(3*t*SR); r=np.random.default_rng(seed).standard_normal(n)*np.exp(-np.arange(n)/SR/t)*g; r[0]=1; return fftconvolve(x,r)[:len(x)]
def scene(a):
    global rng
    i,s,o,mk,split=a; rng=np.random.default_rng(1000+i); (bd,eg,et,fl,N,ex)=MICS[mk]
    say=lambda sp,f,d,l:level(speech(f'{D}/ears2/{sp}_{f}.wav',d),N+l)
    rb=speech(f'{D}/ears2/{s}_rainbow_01_regular.wav',26); rb=level(np.resize(rb,max(len(rb),24*SR)),N); ot=speech(f'{D}/ears2/{o}_rainbow_01_regular.wav',10); g=np.zeros(SR)
    ph=level(echo(sosfilt(B(3,[350,3600]),ot),.02,.07,3),N-14); pe=level(echo(ot,.02,.07,4),N-16)
    k=keys((kbs['tune'] if split=='tune' else kbs['held'])[i%5],11,8,False); mc=load(esc[split]['31'][i%8]); mc=np.resize(mc,4*SR); cl=np.concatenate([pk(k,N+6),pk(mc,N+4),pk(thump(3),N+4)])
    a8=9*SR; no=rb[a8:a8+8*SR]; af=rb[a8+8*SR:a8+14*SR]
    if len(af)<3*SR: af=rb[:5*SR]
    ov=rb[:6*SR]; ov=ov+pk(np.resize(k,len(ov)),N+4)
    parts=[rb[:a8],ph,pe,cl,no,say(s,'rainbow_05_highpitch',7,0),say(s,'sentences_02_loud',6,11),af,say(s,'sentences_01_regular',7,-9),ov,ph[:6*SR]]
    x=np.concatenate([np.r_[p,g] for p in parts]); lab=np.concatenate([np.r_[np.full(len(p),j+1,np.int8),np.zeros(SR,np.int8)] for j,p in enumerate(parts)])
    cln=parts[:9]+[rb[:6*SR]]+[parts[10]]; c=np.concatenate([np.r_[p,g] for p in cln])
    def m(z):
        z=sosfilt(B(2,bd),z)
        if ex=='boom': z=z+1.2*sosfilt(B(2,200,'low'),z)
        return echo(z,eg,et,7)
    w=sosfilt(B(1,3000,'low'),rng.standard_normal(len(x))); w*=amp(fl)/w.std()
    if ex=='hum': w=w+amp(fl-4)*np.sin(2*np.pi*60*np.arange(len(x))/SR)
    if ex=='fan': q=sosfilt(B(2,[80,600]),rng.standard_normal(len(x))); w=w+q*amp(fl+4)/q.std()
    n=f'{split}_{s}_{mk}'; np.clip(m(x)+w,-1,1).astype(np.float32).tofile(f'{O}/{n}.f32'); m(c).astype(np.float32).tofile(f'{O}/{n}.ref'); lab[::F].tofile(f'{O}/{n}.lab')
    return dict(name=n,split=split,mic=mk,spk=s)
def one(a):
    tag,m=a; y=np.fromfile(f'out/{tag}/{m["name"]}.f32',np.float32)[LAT:]; c=np.fromfile(f'{O}/{m["name"]}.ref',np.float32); L=np.fromfile(f'{O}/{m["name"]}.lab',np.int8)
    n=min(len(y)//F-1,len(L)); fr=lambda z:z[:n*F].reshape(n,F); L=L[:n]; pkv=np.abs(fr(y)).max(1); ye=np.sqrt((fr(y)**2).mean(1)); ce=np.sqrt((fr(c)**2).mean(1)); r={}
    N=MICS[m['mic']][4]; out=20*np.log10(np.percentile(ye[L==5],95)+1e-9)       # leaks count when within 40 dB of the user's own output
    for j,nm in enumerate(SEG,1):
        q=L==j
        if nm in('phone','person','clicks','phone2'): r[nm]=(pkv[q]>amp(out-32)).mean()*100
        else:
            ref=np.percentile(ce[q],95); act=q&(ce>ref*amp(-20)); g=np.median(ye[act]/ce[act]); g=max(g,1e-4); r[nm]=(ye[act]<ce[act]*g*amp(-20)).mean()*100 if np.median(ye[act]/ce[act])>1e-4 else 100.
    try: r['setup']=open(f'out/{tag}/{m["name"]}.f32.setup').read().split()
    except OSError: r['setup']=[]
    return r
if __name__=='__main__':
    if sys.argv[1]=='make':
        os.makedirs(O,exist_ok=True); S=json.load(open(f'{D}/ears2/pick.json')); mk=list(MICS); A=[]
        for i,s in enumerate(S):
            sp='tune' if i%2==0 else 'held'; o=S[(i+2)%24]
            for j in range(5): A.append((i*5+j,s,o,mk[(i//2+2*j+(i%2))%10],sp))
        with ProcessPoolExecutor(8) as ex: M=list(ex.map(scene,A))
        json.dump(M,open(O+'/manifest.json','w')); print(len(M),'scenes')
    else:
        M=[m for m in json.load(open(O+'/manifest.json')) if m['split'] in os.environ.get('SPLIT','tune').split(',')]
        for tag in sys.argv[2:]:
            with ProcessPoolExecutor(8) as ex: R=list(ex.map(one,[(tag,m) for m in M]))
            print(f'== {tag}  setup ok {sum(r["setup"][:1]==["2"] for r in R)}/{len(R)}   (left: % user speech lost, right: % other sound heard)'); C=['normal','high','shout','after','soft','over','|','phone','person','clicks','phone2']
            print(f'{"":10s}'+' '.join(f'{c:>6s}' for c in C)); line=lambda n,Q,f=np.mean:print(f'{n:10s}'+' '.join('     |' if c=='|' else f'{f([r[c] for r in Q]):6.1f}' for c in C))
            line('mean',R); line('worst',R,max)
            if os.environ.get('FULL'):
                for key in('mic','spk'):
                    for v in sorted({m[key] for m in M}): line(v,[r for r,m in zip(R,M) if m[key]==v])
            json.dump([dict(m,**r) for m,r in zip(M,R)],open(f'out/{tag}.wide.json','w'),default=float)

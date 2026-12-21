"""A phone call on speaker, and other people, near a talker. Writes phone/<name>.f32 plus masks, then measures renders.
  phone.py make            build scenes
  phone.py measure tag:lat ...   % of frames above -55 dBFS while only the other voice talks, and speech lost from the user"""
import sys,os,json,numpy as np
src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'corpus.py')).read(); exec(src[:src.index("man=[]; mics=")])
O='phone'; os.makedirs(O,exist_ok=True); F=480
def level(x,d): return x*amp(d)/rmsact(x)
def speaker(x,kind):
    if kind=='phone': x=sosfilt(butter(3,[350,3600],'band',fs=SR,output='sos'),x)          # call bandwidth, tiny speaker
    n=int(.35*SR); r=np.random.default_rng(3).standard_normal(n)*np.exp(-np.arange(n)/SR/.07)*.02; r[0]=1   # across the room
    return fftconvolve(x,r)[:len(x)]
def make():
    man=[]; al={'tune':['p001','p002','p004','p006'],'held':['p047','p061','p075','p090']}
    for split,S in al.items():
        for i,s in enumerate(S):
            o=S[(i+1)%4]; other=speech(f'{D}/ears/{o}_rainbow_01_regular.wav',12)
            for sty,f,lv in(('normal','sentences_04_regular',-26),('soft','sentences_01_regular',-36)):
                p=f'{D}/ears/{s}_{f}.wav'
                if not os.path.exists(p): p=f'{D}/ears/{s}_rainbow_01_regular.wav'
                me=level(speech(p,10),lv); warm=level(speech(f'{D}/ears/{s}_rainbow_01_regular.wav',8),-26)
                for kind in('phone','person'):
                    for rel in(-8,-12,-16,-20,-26):
                        ot=level(speaker(other,kind),-26+rel); g=np.zeros(SR)
                        parts=[(warm,1),(g,0),(ot,2),(g,0),(me,1),(g,0),(ot[:6*SR],2),(g,0),(me[:5*SR],1),(g,0)]
                        x=np.concatenate([a for a,_ in parts]); lab=np.concatenate([np.full(len(a),k,np.int8) for a,k in parts]); n0=len(warm)+SR
                        mk=('dynamic','headset','usb','condenser')[i]; y=np.clip(mic(x,mk)+room(len(x),mk),-1,1).astype(np.float32)
                        n=f'{split}_{s}_{sty}_{kind}{-rel}'; y.tofile(f'{O}/{n}.f32'); lab.tofile(f'{O}/{n}.lab'); mic(x,mk).astype(np.float32).tofile(f'{O}/{n}.ref')
                        man.append(dict(name=n,split=split,style=sty,kind=kind,rel=rel,warm=n0))
    json.dump(man,open(O+'/manifest.json','w')); print(len(man),'scenes')
def one(m,tag,lat):
    y=np.fromfile(f'out/{tag}/{m["name"]}.f32',np.float32)[lat:]; c=np.fromfile(f'{O}/{m["name"]}.ref',np.float32); lab=np.fromfile(f'{O}/{m["name"]}.lab',np.int8)
    n=len(y)//F-1; fr=lambda z:z[:n*F].reshape(n,F); L=fr(lab)[:,0]; pk=np.abs(fr(y)).max(1); ye=np.sqrt((fr(y)**2).mean(1)); ce=np.sqrt((fr(c)**2).mean(1)); w=m['warm']//F; t=np.arange(n)>w
    me=(L==1)&t; ref=np.percentile(ce[me],95); act=me&(ce>ref*amp(-25)); g=np.median(ye[act]/ce[act])
    if g<1e-6: lost=100.
    else: lost=(ye[act]<ce[act]*g*amp(-20)).mean()*100
    o=(L==2)&t; return (pk[o]>amp(-55)).mean()*100,lost
def measure():
    M=json.load(open(O+'/manifest.json')); only=os.environ.get('SPLIT','tune')
    for a in sys.argv[2:]:
        tag,lat=a.split(':'); R=[(m,*one(m,tag,int(lat))) for m in M if m['split']==only]
        row=lambda k:' '.join(f'{-r}:{np.mean([a for m,a,_ in R if m["kind"]==k and m["rel"]==r]):5.1f}' for r in(-8,-12,-16,-20,-26))
        print(f'{tag:12s} heard% phone[{row("phone")}] person[{row("person")}] | user lost% normal {np.mean([b for m,_,b in R if m["style"]=="normal"]):.1f} soft {np.mean([b for m,_,b in R if m["style"]=="soft"]):.1f}')
    
if __name__=='__main__': make() if sys.argv[1]=='make' else measure()

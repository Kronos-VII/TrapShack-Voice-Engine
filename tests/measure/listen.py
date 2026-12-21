import numpy as np,json,os,sys,soundfile as sf
import matplotlib; matplotlib.use('Agg'); import matplotlib.pyplot as plt
dst=sys.argv[1]; os.makedirs(dst,exist_ok=True); M={m['name']:m for m in json.load(open('corpus/manifest.json'))}
sp=[m for m in M.values() if m['split']=='held' and m['scene']=='speech' and m['noise']!='none']
def pick(st,no): 
    c=[m for m in sp if m['style']==st and (no is None or m['noise'] in no)]; return c[0]['name'] if c else None
S=[('soft-speech-typing',pick('soft',('typing','typing_rec','gaming')) or pick('soft',None)),('normal-speech-typing',pick('normal',('typing','typing_rec','gaming')) or pick('normal',None)),('loud-speech-noise',pick('loud',None)),
   ('typing-only-recorded','held_N_typing_rec_5-205090-A-32_12'),('gaming-keys-worst-case','held2_G_redink_18_12_headset'),('desk-knocks-only','held_N_knock_5-250026-B-30_12')]
V=[('0-original','raw',0),('1-v041-gate100','f4_max',512),('2-v041-default','f4_def',512),('3-v050-default','f5_def',1536),('4-v050-gate100','f5_max',1536)]
fig,ax=plt.subplots(len(S),len(V),figsize=(26,3.1*len(S)),squeeze=False)
for r,(lab,n) in enumerate(S):
    m=M[n]; c=np.fromfile(f'corpus/{n}.ref',np.float32) if m['scene']=='speech' else None; print(lab,n,m['mic'])
    for k,(v,t,lat) in enumerate(V):
        y=np.fromfile(f'corpus/{n}.f32' if t=='raw' else f'out/{t}/{n}.f32',np.float32)[lat:]; g=1.
        if c is not None:
            L=min(len(y),len(c))//480*480; e=np.sqrt((c[:L].reshape(-1,480)**2).mean(1)); a=e>np.percentile(e,95)*.1
            yy=y[:L].reshape(-1,480)[a]; g=10**(-23/20)/np.sqrt((yy**2).mean())
        z=y*g; pk=np.abs(z).max(); 
        if pk>.99: print('  peak',v,round(pk,2)); z=np.clip(z,-1,1)
        sf.write(f'{dst}/{lab}__{v}.wav',z,48000,subtype='PCM_24')
        ax[r,k].specgram(z+1e-7*np.random.randn(len(z)),1024,48000,noverlap=512,vmin=-140,vmax=-50,cmap='magma'); ax[r,k].set_ylim(0,10000); ax[r,k].set_title(f'{lab} {v}',fontsize=9)
plt.tight_layout(); plt.savefig('out/spec.png',dpi=62)

"""Word retention: Whisper base.en on loudness-matched audio against the EARS transcripts."""
import sys,json,re,numpy as np,os
from multiprocessing import Pool
from scipy.signal import resample_poly
def norm(t): return re.sub(r"[^a-z0-9' ]",' ',t.lower().replace('-',' ')).split()
def ed(r,h):
    d=np.arange(len(h)+1)
    for i,a in enumerate(r,1):
        p=d.copy(); d[0]=i
        for j,b in enumerate(h,1): d[j]=min(p[j]+1,d[j-1]+1,p[j-1]+(a!=b))
    return int(d[-1])
def lcs(r,h):
    d=np.zeros(len(h)+1,int)
    for a in r:
        p=d.copy()
        for j,b in enumerate(h,1): d[j]=p[j-1]+1 if a==b else max(p[j],d[j-1])
    return int(d[-1])
def init():
    global W; from faster_whisper import WhisperModel; W=WhisperModel('base.en',device='cpu',compute_type='int8',download_root='models',cpu_threads=2,local_files_only=True)
def job(a):
    m,tag,lat=a; p=f'corpus/{m["name"]}.'+('ref' if tag=='ref' else 'f32') if tag in('ref','raw') else f'out/{tag}/{m["name"]}.f32'
    x=np.fromfile(p,np.float32)[lat:]; b=m['first'][1]+24000; x=x[:b]
    x=x*(.06/(np.sqrt((x[np.abs(x)>np.abs(x).max()*.05]**2).mean())+1e-9)); x=np.clip(resample_poly(x,1,3),-1,1).astype(np.float32)
    s,_=W.transcribe(x,beam_size=1,language='en',condition_on_previous_text=False,temperature=0,vad_filter=False)
    return m['name'],tag,norm(' '.join(q.text for q in s))
if __name__=='__main__':
    import os as _o; ST=_o.environ.get('STY','soft,normal,loud,whisper').split(','); M=[m for m in json.load(open('corpus/manifest.json')) if m['scene']=='speech' and m['split'] in sys.argv[1].split(',') and m['style'] in ST]
    T=json.load(open('dl/ears/transcripts.json')); tags=[t.split(':') for t in sys.argv[2:]]
    J=[(m,t,int(l)) for m in M for t,l in tags]
    with Pool(7,init) as P: R=P.map(job,J,chunksize=2)
    H={(n,t):h for n,t,h in R}; print('words retained'); out={}
    for m in M:
        key=m['file'].split('_',1)[1]; ref=norm(T[key]); full=16*48000<=m['first'][1]-m['first'][0]
        for t,_ in tags:
            # Reference transcript for whole files; Whisper on clean audio when the clip was cut at 16 s.
            r=H[(m['name'],'ref')] if full and 'ref' in dict(tags) else ref
            out.setdefault((t,m['style'],m['noise']!='none'),[]).append((lcs(r,H[(m['name'],t)]),len(r),ed(r,H[(m['name'],t)]),m['name']))
    json.dump({'|'.join(map(str,k)):v for k,v in out.items()},open(f'out/wer_{sys.argv[1].replace(",","_")}.json','w'))
    for st in('soft','normal','loud','whisper'):
        for nz in(False,True): print(f'{st:8s}{"+noise" if nz else "clean":7s}'+'  '.join(f'{t} {100*sum(q[0] for q in out[(t,st,nz)])/sum(q[1] for q in out[(t,st,nz)]):5.1f}%' for t,_ in tags if (t,st,nz) in out),' words',sum(q[1] for q in out[(tags[0][0],st,nz)]) if (tags[0][0],st,nz) in out else 0)

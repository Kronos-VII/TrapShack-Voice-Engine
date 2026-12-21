import sys,io,zipfile,urllib.request,json,os
from concurrent.futures import ThreadPoolExecutor
out=sys.argv[1]
class R(io.RawIOBase):
    def __init__(s,u):
        r=urllib.request.urlopen(urllib.request.Request(u,method='HEAD')); s.u=r.url; s.n=int(r.headers['Content-Length']); s.p=0
    def seekable(s): return True
    def readable(s): return True
    def tell(s): return s.p
    def seek(s,o,w=0): s.p=o if w==0 else (s.p+o if w==1 else s.n+o); return s.p
    def readinto(s,b):
        if s.p>=s.n: return 0
        e=min(s.n,s.p+len(b))-1
        d=urllib.request.urlopen(urllib.request.Request(s.u,headers={'Range':f'bytes={s.p}-{e}'})).read()
        b[:len(d)]=d; s.p+=len(d); return len(d)
def job(sp):
    z=zipfile.ZipFile(io.BufferedReader(R(f'https://github.com/facebookresearch/ears_dataset/releases/download/dataset/{sp}.zip'),1<<20))
    names=[i for i in z.infolist() if i.filename.endswith('.wav')]
    want=('sentences_01_regular','sentences_02_loud','sentences_03_whisper','sentences_04_regular','sentences_05_regular','sentences_01_loud','sentences_02_regular','rainbow_01_regular','rainbow_02_loud','rainbow_03_whisper')
    got=[]
    for i in names:
        b=os.path.basename(i.filename)[:-4]
        if b in want:
            open(os.path.join(out,f'{sp}_{b}.wav'),'wb').write(z.read(i)); got.append((b,i.file_size))
    return sp,len(names),got,[os.path.basename(i.filename) for i in names][:400] if sp=='p001' else None
with ThreadPoolExecutor(6) as ex:
    for sp,n,got,l in ex.map(job,['p001','p002','p004','p006','p010','p014','p020','p033','p047','p061','p075','p090']):
        print(sp,n,sum(g[1] for g in got)//1000000,'MB',len(got))
        if l: print([x for x in l if x.startswith(('sent','rain'))])

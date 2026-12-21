import sys,urllib.request,json,os,csv,io
from concurrent.futures import ThreadPoolExecutor
out=sys.argv[1]; rev='33c8ce9eb2cf0b1c2f8bcf322eb349b6be34dbb6'
b=f'https://raw.githubusercontent.com/karolpiczak/ESC-50/{rev}/'
m=urllib.request.urlopen(b+'meta/esc50.csv').read().decode(); open(out+'/esc50.csv','w').write(m)
f=[r['filename'] for r in csv.DictReader(io.StringIO(m)) if r['category'] in('keyboard_typing','mouse_click','door_wood_knock')]
def g(n): open(f'{out}/{n}','wb').write(urllib.request.urlopen(b+'audio/'+n).read())
with ThreadPoolExecutor(12) as ex: list(ex.map(g,f))
print('esc',len(f))

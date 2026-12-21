import json,sys,os
tag,prof=sys.argv[1],sys.argv[2]; flt=sys.argv[3] if len(sys.argv)>3 else ''
P={'cal':'-60|-26|-40|-15','def':'-58|-24|0|0'}[prof]
os.makedirs(f'out/{tag}',exist_ok=True)
with open(f'out/{tag}.jobs','w',newline='\n') as f:
    for m in json.load(open('corpus/manifest.json')):
        if flt in m['name']: f.write(f"corpus/{m['name']}.f32|out/{tag}/{m['name']}.f32|{P}\n")

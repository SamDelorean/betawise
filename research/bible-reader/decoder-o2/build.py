#!/usr/bin/env python3
import argparse,json,subprocess,hashlib,shutil
from pathlib import Path
P=Path(__file__).resolve().parent;A=P.parents[2]/'applets/BibleWise';B=P/'build'
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
ap=argparse.ArgumentParser();ap.add_argument('--opts',nargs='+',choices=['Os','O1','O2','O3','Oz'],default=['Os','O1','O2','O3','Oz']);args=ap.parse_args()
rows=json.loads((B/'rom-results.json').read_text()) if (B/'rom-results.json').exists() else []
for test in [0,1]:
 for opt in args.opts:
  out=B/('test-' if test else 'release-')/opt;out.mkdir(parents=True,exist_ok=True)
  cmd=['make','-C',str(A),'-f','Makefile']
  if opt!='Os':cmd+=['-f',str(P/'decoder-o2.mk'),'DECODER_OPT=-'+opt]
  if opt!='Os':
   base=out.parent/'Os'
   for name in ['BibleWise','Search','Formatting','Resources']:
    for f in base.glob(name+'.*'):
     if f.is_file() and (f.name.startswith(name+'.o') or f.suffix=='.d'):shutil.copyfile(f,out/f.name)
  cmd += ['VERSION=KJV',f'TESTING={test}',f'BUILD_DIR={out}',f'BUILD={out}']
  with (out/'build.log').open('a') as log:subprocess.run(cmd,check=True,stdout=log,stderr=subprocess.STDOUT)
  if opt!='Os':
   # A new mode stamp can rebuild copied objects on the first pass. Restore
   # exact baseline objects after that stamp exists, then relink once.
   for name in ['BibleWise','Search','Formatting','Resources']:
    for f in base.glob(name+'.*'):
     if f.is_file() and (f.name.startswith(name+'.o') or f.suffix=='.d'):shutil.copyfile(f,out/f.name)
   with (out/'build.log').open('a') as log:subprocess.run(cmd,check=True,stdout=log,stderr=subprocess.STDOUT)
  commands=subprocess.check_output(cmd+['-n','-W','Decoder.c',str(out/'Decoder.o')],text=True)
  (out/'decoder-command.txt').write_text(commands)
  image=out/'BibleWise.OS3KApp';elf=out/'BibleWise.elf'
  sizes=subprocess.check_output(['m68k-linux-gnu-size','-A',str(elf)],text=True);(out/'sections.txt').write_text(sizes)
  syms={x[2]:int(x[0],16) for l in subprocess.check_output(['m68k-linux-gnu-nm','-n',str(elf)],text=True).splitlines() if len(x:=l.split())==3}
  (out/'symbols.json').write_text(json.dumps(syms,indent=2)+'\n')
  rows=[x for x in rows if (x['testing'],x['decoder_opt'])!=(test,opt)]
  rows.append(dict(testing=test,decoder_opt=opt,image_bytes=image.stat().st_size,image_sha256=sha(image),objects={n:sha(out/(n+'.o')) for n in ['BibleWise','Decoder','Search','Formatting','Resources']},sections=sizes))
for t in [0,1]:
 a=next(x for x in rows if x['testing']==t and x['decoder_opt']=='Os')
 for b in [x for x in rows if x['testing']==t and x['decoder_opt']!='Os']:
  assert all(a['objects'][n]==b['objects'][n] for n in ['BibleWise','Search','Formatting','Resources'])
  assert a['objects']['Decoder']!=b['objects']['Decoder']
(B/'rom-results.json').write_text(json.dumps(rows,indent=2)+'\n')
print([(x['testing'],x['decoder_opt'],x['image_bytes']) for x in rows])

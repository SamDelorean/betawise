#!/usr/bin/env python3
"""Use the production BibleWise acceptance harness against isolated built applets."""
import argparse,importlib.util,sys,subprocess,json
from pathlib import Path
P=Path(__file__).resolve().parent;ROOT=P.parents[3];A=ROOT/'betawise/applets/BibleWise';H=ROOT/'betawise/tests/mame/asneo'
sys.path.insert(0,str(H));spec=importlib.util.spec_from_file_location('bible_accept',H/'check-biblewise.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
from biblewise_cases import reference
from bible_fonts import font_image
ap=argparse.ArgumentParser();ap.add_argument('--opt',choices=['Os','O1','O2','O3','Oz'],required=True);args=ap.parse_args()
native=P/'build/test-'/args.opt;facade=P/'build'/('facade-'+args.opt);facade.mkdir(exist_ok=False)
for f in A.iterdir():
 if f.name!='build':(facade/f.name).symlink_to(f,target_is_directory=f.is_dir())
(facade/'build').mkdir();(facade/'build/data').symlink_to(A/'build/data',target_is_directory=True)
fid=int.from_bytes(font_image('book_small').read_bytes()[20:22],'big');(facade/'build'/('KJV-test-'+hex(fid))).symlink_to(native,target_is_directory=True)
m.APP=facade
original_run=m.subprocess.run
def run(cmd,*a,**kw):
 if cmd[0]=='make':
  assert cmd[2]==str(facade);return subprocess.CompletedProcess(cmd,0)
 return original_run(cmd,*a,**kw)
m.subprocess.run=run

def cases(books):
 out=[dict(name='Initial Genesis',chapter=0,verse=1,numbered=1)]
 # Revisit every measured chapter from another chapter; none is a same-chapter seek.
 for repeat in range(3):
  for label,ref,ch in [('Psalm119','Ps 119',596),('Genesis1','Gen 1',0),('John3','John 3',999),('Psalm117','Ps 117',594)]:
   out.append(dict(name=f'{label}-{repeat}',keys=reference(ref),chapter=ch,verse=1,numbered=1))
 return out
m.reader_cases=cases
sys.argv=[str(H/'check-biblewise.py'),'--case','reader','--vendor-font','book_small','--output',str(P/'build'/('neo-'+args.opt))]
m.main()

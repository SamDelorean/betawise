#!/usr/bin/env python3
"""Extract unmodified recorded patches; browser verifier supplies buffer snapshots."""
import argparse,gzip,hashlib,json,subprocess
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--repo',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--start',type=int,default=0);p.add_argument('--count',type=int,default=100);a=p.parse_args()
f=a.repo/'sequential_traces/automerge-paper.json.gz';d=json.loads(gzip.decompress(f.read_bytes()))
# Independently validate the complete upstream recording before selecting its prefix.
s=d['startContent'];patches=[];seed=s
for t in d['txns']:
 for pos,n,text in t['patches']:
  assert 0<=pos<=pos+n<=len(s)
  if len(patches)==a.start: seed=s
  s=s[:pos]+text+s[pos+n:];patches.append([pos,n,text])
assert s==d['endContent']
a.output.mkdir(parents=True,exist_ok=False)
(a.output/'input.json').write_text(json.dumps(dict(start=seed,patches=patches[a.start:a.start+a.count],provenance=dict(repo='https://github.com/josephg/editing-traces',commit=subprocess.check_output(['git','-C',str(a.repo),'rev-parse','HEAD'],text=True).strip(),file=str(f.relative_to(a.repo)),sha256=hashlib.sha256(f.read_bytes()).hexdigest(),total_patches=len(patches),start_patch=a.start,full_final_verified=True)),indent=2))

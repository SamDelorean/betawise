#!/usr/bin/env python3
"""Reproduce persistent observer ABI transparency and original AlphaWord coverage."""
from pathlib import Path
import argparse,json,subprocess,sys
here=Path(__file__).resolve().parent;repo=here.parents[2]
p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);a=p.parse_args()
out=a.output.resolve();out.mkdir(parents=True,exist_ok=False)
def run(*args):subprocess.run([sys.executable,*map(str,args)],cwd=repo,check=True)
run(here/'run.py','--persistent','--output',out/'api')
base=out/'base'
run(repo/'tests/mame/asneo/check-cowriter.py','--history','none','--companion-disabled','--prepare-only','--output',base)
results=[]
for scenario in ('typing','replace','spell','thesaurus'):
 baseline=out/(scenario+'-baseline');hooked=out/(scenario+'-hooked')
 run(here/'ui.py','--base',base,'--output',baseline,'--scenario',scenario,'--baseline')
 run(here/'ui.py','--base',base,'--output',hooked,'--scenario',scenario,'--compare-to',baseline)
 results.append(json.loads((hooked/'acceptance.json').read_text()))
(out/'acceptance.json').write_text(json.dumps(results,indent=2)+'\n')
print('PASS persistent widget/scanner suite',results)

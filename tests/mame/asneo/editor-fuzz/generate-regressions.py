#!/usr/bin/env python3
"""Generate the permanent reduced cases without downloading a corpus or npm."""
import argparse,importlib.util,json
from pathlib import Path
here=Path(__file__).resolve().parent
p=argparse.ArgumentParser();p.add_argument('--output',type=Path,required=True);a=p.parse_args()
a.output.mkdir(parents=True,exist_ok=False)
spec=importlib.util.spec_from_file_location('gtk_oracle',here/'gtk-oracle.py');oracle=importlib.util.module_from_spec(spec);spec.loader.exec_module(oracle)
fixtures=json.loads((here/'regressions.json').read_text());cases=[]
for i,item in enumerate(fixtures['cases']):
 result=oracle.run(item['spec']);initial=result['steps'][result['edits']]
 assert {k:initial[k]for k in ('text','caret')}==item['after_initial_edits'],item['id']
 cases.append(dict(index=i,name=item['id'],spec=item['spec'],**result))
output=dict(seed=0,reference='GtkSourceView 4; maintained minimal regressions',cases=cases)
(a.output/'cases.json').write_text(json.dumps(output,indent=2)+'\n')
print('PASS authored regressions',len(cases))

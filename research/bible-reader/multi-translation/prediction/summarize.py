#!/usr/bin/env python3
"""Consolidate the complete, validated predictor sweep and render its tables."""
import hashlib,json,platform,subprocess,zlib
from pathlib import Path
HERE=Path(__file__).resolve().parent
BUILD=HERE/'build'
PAIRS=['KJV-NKJV','ESV-NASB']
FAMILIES=['target-order0','target-order1','target-order2','aligned-source','aligned-mixed','edit-global','edit-mixed','zlib-independent','zlib-source-dictionary','run-delta']
LABELS=['Token frequency only','Previous target token','Previous two target tokens','Aligned source predictor','Aligned source plus target context','Global edit model control','Contextual edit predictor','Unseeded DEFLATE','Source-seeded DEFLATE','Original run Huffman delta']
reports={}
for pair in PAIRS:
    for view in ['full','body']:
        r=json.loads((BUILD/(pair+'-'+view)/'results.json').read_text())
        assert len(r['candidates'])==47,(pair,view,len(r['candidates']))
        for name,c in r['candidates'].items():
            assert c['verified_chapters']==1189
            path=BUILD/(pair+'-'+view)/(name+'.bin')
            assert hashlib.sha256(path.read_bytes()).hexdigest()==c['artifact_sha256']
        reports[pair+'-'+view]=r

def best(r,family=None,coder=None):
    candidates={k:v for k,v in r['candidates'].items() if (family is None or v['family']==family) and (coder is None or v['coder']==coder)}
    key=min(candidates,key=lambda k:candidates[k]['total_bytes'])
    return dict(name=key,**candidates[key])
def ki(n):return f'{n/1024:,.1f}'
def table(headers,rows):return '\n'.join(['| '+' | '.join(headers)+' |','|'+'|'.join(['---']*len(headers))+'|']+['| '+' | '.join(str(x) for x in row)+' |' for row in rows])
text='## Complete measured backends\n\nSizes are KiB (1,024 bytes), including the base, all stored prediction/alignment\nresources, and separate Full search indices. Each family selects its smallest\nmeasured Huffman/arithmetic and context-budget variant.\n\n'
for view,title in [('full','All production headings and formatting retained'),('body','Body text only diagnostic')]:
    rs=[reports[p+'-'+view] for p in PAIRS]
    rows=[['Independent production codec']+[ki(r['independent_bytes']) for r in rs],['Shared dictionary only']+[ki(r['shared_bytes']) for r in rs]]
    rows += [[label]+[ki(best(r,family)['total_bytes']) for r in rs] for family,label in zip(FAMILIES,LABELS)]
    text+='### '+title+'\n\n'+table(['Backend']+PAIRS,rows)+'\n\n'
text+='### Best prediction model accounting\n\n'
rows=[]
for key,r in reports.items():
    b=best(r);delta=best(r,'run-delta')
    rows.append([key,b['family'],b['coder'],ki(b['context_bytes']),ki(b['model_bytes']),ki(b['payload_bytes']),ki(b['total_bytes']),f"{100*(1-b['total_bytes']/delta['total_bytes']):.1f}%",f"{100*(1-b['total_bytes']/r['independent_bytes']):.1f}%"])
text+=table(['Case','Family','Coder','Context bytes KiB','All model KiB','Payload KiB','Complete KiB','Saved vs delta','Saved vs independent'],rows)+'\n\n'
text+='### Best Huffman versus arithmetic predictions\n\n'
rows=[]
for key,r in reports.items():
    preds={k:v for k,v in r['candidates'].items() if v['family'] in ['aligned-source','aligned-mixed','edit-mixed']}
    for coder in ['huffman','arithmetic']:
        b=min((v for v in preds.values() if v['coder']==coder),key=lambda v:v['total_bytes'])
        rows.append([key,coder,b['family'],ki(b['model_bytes']),ki(b['payload_bytes']),ki(b['total_bytes'])])
text+=table(['Case','Coder','Family','Model KiB','Payload KiB','Complete KiB'],rows)+'\n\n'
text+='### Incremental cost of adding the second translation\n\n'
rows=[]
for key,r in reports.items():
    b=best(r);d=best(r,'run-delta')
    rows.append([key,ki(r['independent_bytes']-r['base_bytes']),ki(d['total_bytes']-r['base_bytes']),ki(b['total_bytes']-r['base_bytes']),ki(r['search_bytes'])])
text+=table(['Case','Independent addition','Delta addition','Prediction addition','Both search indices'],rows)+'\n'
result=dict(schema=1,codec_sha256=hashlib.sha256((HERE/'codec.cpp').read_bytes()).hexdigest(),
    arithmetic_core_sha256=hashlib.sha256((HERE.parents[1]/'context_codec.cpp').read_bytes()).hexdigest(),
    driver_sha256=hashlib.sha256((HERE/'measure.py').read_bytes()).hexdigest(),
    environment=dict(python=platform.python_version(),zlib=zlib.ZLIB_RUNTIME_VERSION,
        compiler=subprocess.check_output(['g++','--version'],text=True).splitlines()[0]),
    reports=reports,best={key:best(r) for key,r in reports.items()})
import sys;sys.path.insert(0,str(HERE.parents[1]))
from compact_results import publish
publish(HERE,result)
p=HERE/'README.md';prefix=p.read_text().split('## Complete measured backends')[0]
p.write_text(prefix.rstrip()+'\n\n'+text)
print(text)

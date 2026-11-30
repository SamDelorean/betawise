#!/usr/bin/env python3
"""Consolidate only completed, byte-exact Neo runs; generate the result tables."""
import json,statistics,hashlib
from pathlib import Path
import prepare
P=Path(__file__).resolve().parent;B=P/'build'
load=lambda p:json.loads(p.read_text())
d=load(B/'data-results.json');code=load(B/'code-results.json');verify=load(B/'verification.json')
rows=[];raw=[]
for opt in ['Os','O2']:
 found={}
 for p in (B/'neo').glob(opt+'-*/results.json'):
  for r in load(p):
   assert r['byte_exact'];found.setdefault(r['variant'],[]).append(r);raw.append(dict(**r,opt=opt,record=str(p.relative_to(P))))
 assert set(found)==set(prepare.VARIANTS),(opt,set(prepare.VARIANTS)-set(found))
 for v in prepare.VARIANTS:
  r=found[v];assert len(r)==12
  timing={}
  for s in ['Genesis1','Psalm119','John3','Psalm117']:
   x=[a['seconds'] for a in r if a['sample']==s];assert len(x)==3
   timing[s]=dict(median_seconds=statistics.median(x),min_seconds=min(x),max_seconds=max(x))
  c=code[('huffman' if v=='huffman' else 'rans')+'-'+opt]
  rows.append(dict(variant=v,opt=opt,**d['variants'][v],decoder_rom_bytes=c['decoder_object_rom_bytes'],search_rom_bytes=c['search_object_rom_bytes'],
   data_decoder_search_object_budget_bytes=d['variants'][v]['data_bytes']+c['decoder_object_rom_bytes']+c['search_object_rom_bytes'],
   decoder_struct_bytes=r[0]['decoder_struct_bytes'],search_struct_bytes=r[0]['search_struct_bytes'],heap_bytes=0,
   observed_stack_bytes=max(x['observed_stack_bytes'] for x in r),timings=timing))
result=dict(date='2026-11-30',scope='single KJV; Full search index; current production decoder source versus entropy-only compact rANS; standalone non-PIC diagnostics',
 data=d,code=code,verification=verify,rows=rows,native_case_count=len(raw),native_cases=raw)
import sys;sys.path.insert(0,str(P.parent))
from compact_results import publish
publish(P,result)
lines=['| Codec | Opt | Data ROM (bytes) | Model incl. lookup | Decoder code | Genesis 1 ms | Psalm 119 ms | John 3 ms | Psalm 117 ms | Stack bytes |',
 '|---|---|---:|---:|---:|---:|---:|---:|---:|---:|']
for r in rows:
 t=r['timings'];lines.append('| '+ ' | '.join([r['variant'],r['opt'],str(r['data_bytes']),str(r['model_bytes']),str(r['decoder_rom_bytes']),*[f"{t[s]['median_seconds']*1000:.3f}" for s in ['Genesis1','Psalm119','John3','Psalm117']],str(r['observed_stack_bytes'])])+' |')
(P/'tables.md').write_text('\n'.join(lines)+'\n')
print('Consolidated',len(raw),'byte-exact Neo cases; tables.md and results.json')

#!/usr/bin/env python3
"""Render the measured backend sizes into Markdown tables."""
import json
from pathlib import Path
HERE=Path(__file__).resolve().parent
r=json.loads((HERE/'results.json').read_text())
vs=list(r['translations'])
def kib(n): return f'{n/1024:,.1f}'
def table(headers,rows):
    return '\n'.join(['| '+' | '.join(headers)+' |','|'+'|'.join(['---']*len(headers))+'|']+
                     ['| '+' | '.join(map(str,row))+' |' for row in rows])
base={v:r['translations'][v]['total_bytes'] for v in vs}
text='## Measured backend costs\n\nAll sizes below are KiB (1,024 bytes). Diagonal cells are one translation;\noff-diagonal cells are the combined pair. Row = primary/base, column = added\ntranslation. Each pair selects the smallest independent, shared-direct, pure delta or hybrid delta backend.\n\n'
text+=table(['Base / added']+vs,[[v]+[kib(base[v] if v==w else r['pairs'][v+'->'+w]['best_bytes']) for w in vs] for v in vs])+'\n\n'
text+='Savings against two independent production-style backends:\n\n'
text+=table(['Base / added']+vs,[[v]+['—' if v==w else f"{100*(1-r['pairs'][v+'->'+w]['best_bytes']/(base[v]+base[w])):.1f}%" for w in vs] for v in vs])+'\n\n'
text+='### Independent baselines\n\n'
text+=table(['Translation','Text container','Search','Pruning and verses','Total'],[[v,kib(d['container_bytes']),kib(d['search_bytes']),kib(d['pruning_bytes']+d['verses_bytes']),kib(d['total_bytes'])] for v,d in r['translations'].items()])+'\n\n'
text+='### KJV as the primary translation\n\n'
text+=table(['Added','Independent pair','Shared dictionary','Run Huffman delta','Varint Huffman delta','Added cost over KJV'],[[v]+[kib(x) for x in [p['independent_bytes'],p['shared_bytes'],p['candidates']['runs']['bytes'],p['candidates']['varint']['bytes'],p['best_bytes']-base['KJV']]] for v in vs[1:] for p in [r['pairs']['KJV->'+v]]])+'\n\n'
text+='### Best subset at each bundle size\n\n'
rows=[]
for n in range(2,7):
    b=min((b for b in r['bundles'] if len(b['versions'])==n),key=lambda b:b['best_bytes'])
    rows.append([n,', '.join(b['versions']),b['base'],kib(b['independent_bytes']),kib(b['shared_bytes']),kib(b['best_bytes']),f"{100*(1-b['best_bytes']/b['independent_bytes']):.1f}%"])
text+=table(['Count','Translations','Base','Independent','Shared dictionary','Best backend','Saved'],rows)+'\n\n'
text+='### Growing a bundle with KJV fixed as primary\n\n'
rows=[]
order=['KJV','NKJV','ESV','NASB','CSB','NIV']
for n in range(2,7):
    selected=set(order[:n]);b=next(b for b in r['bundles'] if set(b['versions'])==selected)
    cost=b['base_bytes']['KJV']
    rows.append([', '.join(order[:n]),kib(cost),kib(cost-base['KJV']),f"{100*(1-cost/b['independent_bytes']):.1f}%"])
text+=table(['Translations','KJV base backend','Added over KJV','Saved vs independent'],rows)+'\n\n'
text+='Every subset and direction, both delta candidates, model/record overheads,\nfallback chapter counts and source/artifact hashes are in [results.json](results.json).\n'
p=HERE/'README.md'; old=p.read_text().split('## Measured backend costs')[0]
p.write_text(old.rstrip()+'\n\n'+text)
print(text)

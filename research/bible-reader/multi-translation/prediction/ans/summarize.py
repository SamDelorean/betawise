#!/usr/bin/env python3
"""Audit native outputs and summarize the frozen ROM-ready codec comparison."""
import hashlib,json,platform,statistics,subprocess
from pathlib import Path
import measure as m
HERE=Path(__file__).resolve().parent;BUILD=HERE/'build';PAIRS=['KJV-NKJV','ESV-NASB']
def sha(b):return hashlib.sha256(b).hexdigest()
def table(head,rows):return '\n'.join(['| '+' | '.join(head)+' |','|'+'|'.join(['---']*len(head))+'|']+['| '+' | '.join(map(str,row))+' |' for row in rows])
def ki(n):return f'{n/1024:,.1f}'
def ms(n):return f'{n:.2f}'

def main():
 verification=json.loads((BUILD/'verification.json').read_text());assert verification['passed']
 models={};timings={};native_count=0;stackmax=0;maxspread=0;cohorts={}
 for pair in PAIRS:
  for view in ['full','body']:
   folder=BUILD/(pair+'-'+view);data=json.loads((folder/'results.json').read_text());assert len(data)==len(m.VARIANTS)
   for variant,c in data.items():
    blob=(folder/(variant+'.bin')).read_bytes();assert sha(blob)==c['artifact_sha256']
    assert c['cached_total_bytes']==c['total_bytes']+c['cache_replacement_delta_bytes']
    assert len(blob)==64+c['model_bytes']+20*1189+c['payload_bytes']
   models[pair+'-'+view]=data
  out=BUILD/('neo-'+pair+'-packed');cases=json.loads((out/'results.json').read_text());assert len(cases)==len(m.VARIANTS)*4*3*3
  provenance=json.loads((out/'build-provenance.json').read_text());assert sha((out/'native.c').read_bytes())==provenance['native_c_sha256']
  assert sha((HERE/'native.c').read_bytes())==provenance['native_c_sha256']
  assert 'PASS predictive Neo benchmark' in (out/'mame.log').read_text() and 'FAIL' not in (out/'mame.log').read_text()
  cohorts[pair]=dict(provenance=provenance,bench_sha256=sha((out/'bench.bin').read_bytes()),resource_sha256=sha((out/'resources.bin').read_bytes()),
    native_cases=len(cases),boot=json.loads((out/'boot.json').read_text()))
  grouped={}
  for c in cases:
   assert c['byte_exact'] and c['cached'];raw=(out/(c['name']+'.output.bin')).read_bytes();expected=Path(c['expected']).read_bytes();assert raw==expected and sha(raw)==c['output_sha256']
   grouped.setdefault((c['variant'],c['sample'],c['base_mode']),[]).append(c)
   native_count+=1;stackmax=max(stackmax,c['observed_stack_bytes'])
  per={}
  for (variant,sample,mode),group in grouped.items():
   assert len(group)==3 and len({c['output_sha256'] for c in group})==1
   vals=[c['seconds']*1000 for c in group];spread=max(vals)-min(vals);maxspread=max(maxspread,spread)
   per.setdefault(variant,{}).setdefault(sample,{})[str(mode)]=dict(median_ms=statistics.median(vals),min_ms=min(vals),max_ms=max(vals),
      repeats=3,bytes=group[0]['bytes'],output_sha256=group[0]['output_sha256'])
  timings[pair]=per
 def speed(pair,v,sample='Psalm119',mode=1):return timings[pair][v][sample][str(mode)]['median_ms']
 shortlist={}
 for pair in PAIRS:
  d=models[pair+'-full'];huf=min(['huffman','huffman-fast'],key=lambda v:speed(pair,v));rans=[v for v in d if v.startswith('rans')];tans=[v for v in d if v.startswith('tans')]
  shortlist[pair]=dict(huffman=huf,rans_smallest=min(rans,key=lambda v:d[v]['cached_total_bytes']),rans_fastest=min(rans,key=lambda v:speed(pair,v)),
     tans_smallest=min(tans,key=lambda v:d[v]['cached_total_bytes']),tans_fastest=min(tans,key=lambda v:speed(pair,v)))
 report=dict(schema=1,models=models,timings=timings,shortlist=shortlist,cohorts=cohorts,verification=verification,
    native_cases=native_count,max_observed_stack_bytes=stackmax,max_repeat_spread_ms=maxspread,
    source_sha256={p.name:sha(p.read_bytes()) for p in [HERE/'native.c',HERE/'measure.py',HERE/'dump.cpp',HERE/'neo.py',HERE/'verify.py']},
    environment=dict(python=platform.python_version(),compiler=subprocess.check_output(['m68k-linux-gnu-gcc','--version'],text=True).splitlines()[0]))
 import sys;sys.path.insert(0,str(HERE.parents[2]))
 from compact_results import publish
 publish(HERE,report)
 lines='## Measured results\n\nThese are complete backend data totals with both Full search indices, ready-to-use\nROM models/lookups, fixed source-ID mapping, and the production-style target\nspelling cache. Decoder code/UI/fonts are additional. Times are median of three\nNeo/MAME runs; combined mode decodes the compressed base and reconstructs the\ntarget native-byte token stream. No target text is supplied to the decoder.\n\n'
 lines+='### Useful full-format profiles\n\n';rows=[]
 for pair in PAIRS:
  d=models[pair+'-full'];h=shortlist[pair]['huffman'];hs=speed(pair,h)
  for label,k in [('Fast Huffman','huffman'),('Smallest rANS','rans_smallest'),('Fastest rANS','rans_fastest'),('Smallest tANS hybrid','tans_smallest'),('Fastest tANS hybrid','tans_fastest')]:
   v=shortlist[pair][k];c=d[v]
   rows.append([pair,label,v,ki(c['cached_total_bytes']),ms(speed(pair,v)),f'{100*(1-speed(pair,v)/hs):.2f}%',ki(c['cached_total_bytes']-d[h]['cached_total_bytes'])])
 lines+=table(['Pair','Profile','Variant','Complete KiB','Psalm 119 ms','Faster than fast Huffman','Extra KiB'],rows)+'\n\n'
 for pair in PAIRS:
  d=models[pair+'-full'];h=shortlist[pair]['huffman'];hs=speed(pair,h)
  lines+='### '+pair+' full matrix\n\n';rows=[]
  for v in m.VARIANTS:
   c=d[v];rows.append([v,ki(c['cached_total_bytes']),ki(c['model_bytes']),ki(c['lookup_bytes']),ki(c['payload_bytes']),ms(speed(pair,v)),f'{100*(1-speed(pair,v)/hs):.2f}%'])
  lines+=table(['Variant','Complete KiB','All entropy model KiB','Lookup subset KiB','Payload KiB','Psalm 119 ms','Faster vs fast Huffman'],rows)+'\n\n'
 lines+='### Chapter and pipeline comparison\n\n';rows=[]
 for pair in PAIRS:
  selected=list(dict.fromkeys(shortlist[pair].values()))
  for v in selected:
   for sample in ['Genesis1','Psalm119','John3','Psalm117']:
    rows.append([pair,v,sample,ms(speed(pair,v,sample,0)),ms(speed(pair,v,sample,1)),ms(speed(pair,v,sample,2))])
 lines+=table(['Pair','Variant','Sample','Source-ready bytes ms','Base plus target bytes ms','Source-ready IDs ms'],rows)+'\n\n'
 lines+='### Body-only data diagnostic\n\n';rows=[]
 for pair in PAIRS:
  d=models[pair+'-body']
  for group,prefix in [('Huffman','huffman'),('rANS / Huffman hybrid','rans'),('tANS hybrid','tans')]:
   v=min((v for v in d if v.startswith(prefix)),key=lambda v:d[v]['cached_total_bytes']);c=d[v]
   rows.append([pair,group,v,ki(c['cached_total_bytes']),ki(c['model_bytes']),ki(c['lookup_bytes'])])
 lines+=table(['Pair','Family','Smallest data variant','Complete KiB','Model KiB','Lookup subset KiB'],rows)+'\n\n'
 lines+=f'Frozen final decoder: **{len((BUILD/"bench.bin").read_bytes()):,} bytes** of binary, '
 size=subprocess.check_output(['m68k-linux-gnu-size',str(BUILD/'bench.elf')],text=True).splitlines()[1].split()
 lines+=f'**{size[0]} text bytes**, supporting all tested coders. Diagnostic BSS is {size[2]} bytes, including the 65,536-byte output capture. '
 lines+=f'Maximum observed stack high-water is **{stackmax} bytes**, including the decoder state; it is not additive to the state struct size. '
 lines+=f'The final cohort passes **{native_count:,} native cases**, with maximum three-repeat spread **{maxspread:.6f} ms**.\n'
 p=HERE/'README.md';p.write_text(p.read_text().split('## Measured results')[0].rstrip()+'\n\n'+lines)
 print(json.dumps(dict(shortlist=shortlist,native_cases=native_count,stack_bytes=stackmax,repeat_spread_ms=maxspread),indent=2))
if __name__=='__main__':main()

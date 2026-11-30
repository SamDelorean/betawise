#!/usr/bin/env python3
"""Publish report evidence; keep raw/repeated diagnostics in ignored build trees."""
import copy,json,re
from pathlib import Path
ROOT=Path(__file__).resolve().parent

def pick(data,keys):return {k:data[k] for k in keys if k in data}
def validation(v):
 out={k:x for k,x in v.items() if k not in ['cases','first_search_results']}
 if 'cases' in v:
  out['cases']=[pick(x,['case','passed','pure_tans_analysis']) for x in v['cases'] if 'case' in x]
  if not out['cases']:out.pop('cases')
 return out

def compact(study,data):
 d=copy.deepcopy(data)
 if d.get('compact_schema')==1:return d
 if study=='multi-translation/prediction':
  d.pop('best',None)
  for report in d['reports'].values():
   report.pop('fingerprint',None)
   candidates=report['candidates'];selected=set()
   for family in {x['family'] for x in candidates.values()}:
    for coder in {x['coder'] for x in candidates.values() if x['family']==family}:
     selected.add(min((k for k,v in candidates.items() if v['family']==family and v['coder']==coder),key=lambda k:candidates[k]['total_bytes']))
   report['measured_candidate_count']=len(candidates)
   report['candidates']={k:pick(v,['family','coder','budget','model_bytes','payload_bytes','context_bytes','contexts','total_bytes']) for k,v in candidates.items() if k in selected}
 elif study=='multi-translation/prediction/ans':
  d.setdefault('compiler_flags',next(iter(d['cohorts'].values()))['provenance']['flags'])
  for name,models in d['models'].items():
   if name.endswith('-body'):
    keep={min((k for k in models if k.startswith(prefix)),key=lambda k:models[k]['cached_total_bytes']) for prefix in ['huffman','rans','tans']}
   else:keep=set(models)
   d['models'][name]={k:pick(v,['total_bytes','cached_total_bytes','archive_bytes','model_bytes','lookup_bytes','payload_bytes','source_map_extra_bytes','global_word_cache_bytes','cache_replacement_delta_bytes','family']) for k,v in models.items() if k in keep}
  for pair,variants in d['timings'].items():
   selected=set(d['shortlist'][pair].values())
   for name,samples in variants.items():
    variants[name]={s:{mode:{'median_ms':round(t['median_ms'],6)} for mode,t in modes.items() if name in selected or (s=='Psalm119' and mode=='1')} for s,modes in samples.items() if name in selected or s=='Psalm119'}
  d['cohorts']={k:pick(v,['bench_sha256','native_cases']) for k,v in d['cohorts'].items()}
 elif study=='single-kjv-ans':
  d.pop('native_cases',None)
  d['ram']={}
  for row in d['rows']:
   key=('huffman' if row['variant']=='huffman' else 'rans')+'-'+row['opt']
   ram=pick(row,['decoder_struct_bytes','search_struct_bytes','heap_bytes','observed_stack_bytes'])
   ram['observed_stack_bytes']=max(ram['observed_stack_bytes'],d['ram'].get(key,{}).get('observed_stack_bytes',0))
   d['ram'][key]=ram
  d['measurements']=[dict(variant=x['variant'],opt=x['opt'],seconds={k:v['median_seconds'] for k,v in x['timings'].items()}) for x in d.pop('rows')]
  d['repeats_per_chapter']=3;d['max_repeat_spread_seconds']=max(t['max_seconds']-t['min_seconds'] for row in data['rows'] for t in row['timings'].values())
  for v in d['code'].values():
   v['flags']=[x if not x.startswith('-I') else '-I<decoder-source>' for x in v['flags']]
 elif study=='decoder-o2':
  d.pop('timing_cases',None)
  rom=d.pop('release_and_test_rom');d['rom']={}
  for x in rom:
   k=x['decoder_opt'];prefix='test' if x['testing'] else 'release'
   d['rom'].setdefault(k,{}).update({prefix+'_bytes':x['image_bytes'],prefix+'_sha256':x['image_sha256']})
  for x in rom:
   baseline=next(v for v in rom if v['testing']==x['testing'] and v['decoder_opt']=='Os')
   assert all(x['objects'][n]==baseline['objects'][n] for n in ['BibleWise','Search','Formatting','Resources'])
  ram={sum(int(n) for n in re.findall(r'^\.(?:rom\.ram|ram)\s+(\d+)',x['sections'],re.M)) for x in rom if not x['testing']}
  assert len(ram)==1,'Static RAM differs between release variants'
  d['static_ram_bytes']=ram.pop();d['unchanged_other_objects']=True;d['repeats_per_chapter']=3
  for sample in d['samples']:
   sample.pop('Oz',None)
   for opt,metrics in sample.items():
    if opt!='sample':
     for stats in metrics.values():
      for k in stats:stats[k]=round(stats[k],9)
 if 'verification' in d:d['verification']=validation(d['verification'])
 d['compact_schema']=1
 return d

def publish(folder,data):
 folder=Path(folder);study=folder.relative_to(ROOT).as_posix()
 verify=folder/'build/verification.json'
 if verify.exists():data['verification']=json.loads(verify.read_text())
 result=compact(study,data)
 (folder/'results.json').write_text(json.dumps(result,indent=2)+'\n')
 return result

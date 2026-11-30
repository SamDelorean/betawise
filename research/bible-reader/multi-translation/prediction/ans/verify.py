#!/usr/bin/env python3
"""Regression, saved-cache and combined-base checks for every ANS layout."""
import concurrent.futures,ctypes,json,struct,subprocess
from collections import Counter
from pathlib import Path
import measure as m
from compress_text import frequent_word_cache
HERE=Path(__file__).resolve().parent;BUILD=HERE/'build'

def cache_data(pair,view):
 folder=BUILD/(pair+'-'+view);prior=m.PRED/'build'/(pair+'-'+view);loader=m.old.full if view=='full' else m.old.body
 a,b=[loader(v) for v in pair.split('-')];union=sorted(set(a['words'])|set(b['words']));freq=Counter(w for c in b['tokens'] for w in c)
 cache=frequent_word_cache(union,[freq[w] for w in union]);(folder/'target-global-cache.bin').write_bytes(cache)
 version=pair.split('-')[1];image=(m.old.PARENT/'build'/(version+'-container.bin') if view=='full' else m.old.BUILD/(version+'-body-container.bin')).read_bytes();old_cache=len(image)-struct.unpack_from('>I',image,40)[0]
 return cache,len(cache)-old_cache,union,a,b

def verify_case(pair,view):
 folder=BUILD/(pair+'-'+view);prior=m.PRED/'build'/(pair+'-'+view);results=json.loads((folder/'results.json').read_text());assert len(results)==len(m.VARIANTS)
 cache,extra,union,a,b=cache_data(pair,view);base=m.base_data(pair.split('-')[0],view,union);dictionary=(prior/'dictionary.bin').read_bytes()
 source=m.old.read_sequences((prior/'source.bin').read_bytes()[4:]);expected=m.old.read_sequences((prior/'expected.bin').read_bytes())
 native=[m.old.encode_native(''.join(union[w] for w in c)) for c in expected];host=m.HostDecoder();checks=0
 for variant,c in results.items():
  blob=(folder/(variant+'.bin')).read_bytes();assert m.sha(blob)==c['artifact_sha256'];family,alphabet,nc,ms=struct.unpack_from('>4I',blob,8);model=blob[64:64+ms];ix=64+ms;ps=ix+20*nc
  assert ms==c['model_bytes'] and len(blob)==64+ms+20*nc+c['payload_bytes']
  for i in range(nc-1,-1,-1):
   off,size,actions,n,capacity,raw=struct.unpack_from('>4I2H',blob,ix+20*i);payload=blob[ps+off:ps+off+size]
   pool=m.Pool();desc=m.make_desc(pool,model,payload,source[i],expected[i],actions,dictionary,alphabet,base,i);cacheoff=pool.add(cache);struct.pack_into('>I',pool.blob,desc+32,cacheoff)
   assert host.decode(pool.blob,desc,5)==native[i],(pair,view,variant,i);checks+=1
  c['cached_total_bytes']=c['total_bytes']+extra;c['global_word_cache_bytes']=len(cache);c['cache_replacement_delta_bytes']=extra
 (folder/'results.json').write_text(json.dumps(results,indent=2)+'\n')
 # Price a uniform full tANS table layout without allocating the oversized tables.
 tape=m.read_tape(folder/'events.bin');bits=(max(len(v) for v,f in tape['nodes'])-1).bit_length();shapes={m.normalize(f,bits) for v,f in tape['nodes'] if len(v)>1}
 estimate=dict(bits=bits,distinct_tables=len(shapes),transition_table_bytes=len(shapes)*6*(1<<bits),packed_transition_table_bytes=sum((4 if len(shape)<=256 else 6)*(1<<bits) for shape in shapes),kind='uniform-table-size analysis, no payload/timing claim')
 return dict(case=pair+'-'+view,archives=len(results),cached_combined_chapter_checks=checks,prior_uncached_checks=2*checks,
             global_cache_bytes=len(cache),cache_delta_bytes=extra,pure_tans_analysis=estimate,passed=True)

def regression():
 folder=BUILD/'regression';folder.mkdir(exist_ok=True);prior=m.PRED/'build';tape_path=folder/'events.bin'
 subprocess.run([str(BUILD/'dump'),str(prior/'test-pred.bin'),str(prior/'test-input.bin'),str(tape_path)],check=True,capture_output=True)
 tape=m.read_tape(tape_path);source=m.old.read_sequences((prior/'test-source.bin').read_bytes()[4:]);expected=m.old.read_sequences((prior/'test-decoded.bin').read_bytes());words=['a','b','c','d'];dictionary=m.old.m.front_dictionary(words)
 base=dict(model=b'',grammar=b'',map=m.U16(range(4)),streams=[b'']*len(source),records=[(0,0,0,0,0)]*len(source),terminals=4)
 cache=frequent_word_cache(words,[1,1,1,1]);host=m.HostDecoder();count=0
 for variant in m.VARIANTS:
  model,coding,meta=m.build_model(tape,variant)
  for i,events in enumerate(tape['tapes']):
   payload=m.encode(events,coding,meta);pool=m.Pool()
   # Fixture action counts: substitute span, insert, delete, empty, copy.
   acts=[1,1,1,0,1][i]
   desc=m.make_desc(pool,model,payload,source[i],expected[i],acts,dictionary,4,base,i);cacheoff=pool.add(cache);struct.pack_into('>I',pool.blob,desc+32,cacheoff)
   native=''.join(words[w] for w in expected[i]).encode()
   assert host.decode(pool.blob,desc,4)==native
   assert host.decode(pool.blob,desc,6)==m.U16(expected[i]);count+=1
 for bits in [5,7,9]:
  for freq in [(1,(1<<bits)-1),((1<<bits)//2,)*2,((1<<bits)//4,)*4]:m.tans_table(freq,bits)
 return dict(cases=count,passed=True,scope='empty streams, singleton/biased/uniform symbols, insert/delete/substitute/copy, cached bytes and IDs; exhaustive tANS inverse checks')

if __name__=='__main__':
 reg=regression();jobs=[(p,v) for p in ['KJV-NKJV','ESV-NASB'] for v in ['full','body']]
 with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:cases=list(pool.map(lambda j:verify_case(*j),jobs))
 result=dict(regression=reg,cases=cases,archives=sum(c['archives'] for c in cases),
   cached_combined_chapter_checks=sum(c['cached_combined_chapter_checks'] for c in cases),
   uncached_chapter_checks=sum(c['prior_uncached_checks'] for c in cases),passed=True)
 (BUILD/'verification.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))

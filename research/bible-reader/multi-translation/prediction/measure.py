#!/usr/bin/env python3
"""Measure exact conditional predictors; all model/alignment bytes are stored.

Four independent jobs: --pair KJV-NKJV / ESV-NASB --view full / body.
Run --prepare and --compile once before parallel jobs. No target firmware changes.
"""
import argparse
from collections import Counter
import hashlib, importlib.util, json, pickle, struct, subprocess, sys, zlib
from pathlib import Path
HERE=Path(__file__).resolve().parent
PARENT=HERE.parent
spec=importlib.util.spec_from_file_location('multi_measure',PARENT/'measure.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
from convert_source import read_corpus, encode_native, packed_json
from compress_text import build_container, TOKEN
from build_index import build_index, grammar_summaries
BUILD=HERE/'build'
FAMILIES={0:'target-order0',1:'target-order1',2:'target-order2',3:'aligned-source',4:'aligned-mixed',5:'edit-mixed',6:'edit-global'}
BUDGETS=[0,32768,65536,131072]

def digest(b):return hashlib.sha256(b).hexdigest()
def records(version):
    image=(PARENT/'build'/(version+'-container.bin')).read_bytes()
    ms,nw,ds,hs,nc,_,nr,_=struct.unpack_from('>8I',image,8)
    offset=64+ms+ds+hs+4*nr
    return [struct.unpack_from('>IIIHH',image,offset+16*i) for i in range(nc)]

def full(version):return m.corpus(version,PARENT/'build')
def body(version):
    cache=BUILD/(version+'-body.pickle')
    d=full(version);key=d['key']+'-body1'
    if cache.exists():
        value=pickle.loads(cache.read_bytes())
        if value['key']==key:return value
    corpus,source=read_corpus(m.APP/'upstream',version.lower())
    chapters=['\n'.join(c)+'\n' for b in corpus for c in b['chapters']]
    blocks=[encode_native(c) for c in chapters];tokens=[TOKEN.findall(c) for c in chapters]
    meta=[];first=0
    for b in corpus:meta.append([b['name'],first,len(b['chapters'])]);first+=len(b['chapters'])
    image,words=build_container(blocks,meta,[r[3] for r in records(version)],tokens)
    index,vocab=build_index(blocks,words);prune=grammar_summaries(words,image)
    ms,nw,ds,hs,nc,_,nr,_=struct.unpack_from('>8I',image,8);off=64+ms+ds+hs
    rules=[struct.unpack_from('>HH',image,off+4*i) for i in range(nr)];off+=4*nr
    rec=[struct.unpack_from('>IIIHH',image,off+16*i) for i in range(nc)]
    value=dict(key=key,source_sha256=d['source_sha256'],words=words,tokens=tokens,rules=rules,
        dictionary_bytes=ds,container_bytes=len(image),direct_sizes=[r[1] for r in rec],direct_model_bytes=hs,
        search_bytes=len(index),pruning_bytes=len(prune),verses_bytes=2*nc,vocabulary=vocab,
        chapter_hashes=[digest(b) for b in blocks],native_bytes=sum(map(len,blocks)),production_sha256=digest(image))
    cache.write_bytes(pickle.dumps(value));(BUILD/(version+'-body-container.bin')).write_bytes(image)
    (BUILD/(version+'-body-search.bin')).write_bytes(index)
    return value

def total(d):return sum(d[k] for k in ['container_bytes','search_bytes','pruning_bytes','verses_bytes'])
def sequences(seqs):
    return struct.pack('>I',len(seqs))+b''.join(struct.pack('>I',len(s))+struct.pack('>'+str(len(s))+'H',*s) for s in seqs)
def read_sequences(blob):
    count=struct.unpack_from('>I',blob)[0];pos=4;result=[]
    for _ in range(count):
        n=struct.unpack_from('>I',blob,pos)[0];pos+=4
        result.append(list(struct.unpack_from('>'+str(n)+'H',blob,pos)));pos+=2*n
    assert pos==len(blob);return result

def actions(a,b,use_copy):
    result=[]
    def add(kind,n):
        if not n:return
        if result and result[-1][0]==kind:result[-1]=(kind,result[-1][1]+n)
        else:result.append((kind,n))
    for kind,i,j,k,l in m.align(a,b,'verse'):
        if kind=='equal':add(0 if use_copy else 3,j-i)
        else:
            paired=min(j-i,l-k);add(3,paired);add(1,j-i-paired);add(2,l-k-paired)
    assert all(0<n<65536 for k,n in result)
    return result

def input_blob(alphabet,source,target,plans,bounds):
    out=bytearray(struct.pack('>II',alphabet,len(source)))
    for a,b,plan,bound in zip(source,target,plans,bounds):
        out.extend(struct.pack('>I',len(a))+struct.pack('>'+str(len(a))+'H',*a))
        out.extend(struct.pack('>I',len(b))+struct.pack('>'+str(len(b))+'H',*b))
        out.extend(struct.pack('>I',len(plan)))
        for kind,n in plan:out.extend(struct.pack('>BH',kind,n))
        out.extend(struct.pack('>HH',bound[3],bound[4]))
    return bytes(out)

def compile_codec():
    BUILD.mkdir(parents=True,exist_ok=True)
    subprocess.run(['g++','-O2','-std=c++17',str(HERE/'codec.cpp'),'-o',str(BUILD/'codec')],check=True)

def regression():
    src=[[1,2,1,2]*1000,[],[0,1],[],[1]]
    tgt=[[3,2,3,2]*1000,[2],[],[],[1]]
    baseplans=[[(3,4000)],[(2,1)],[(1,2)],[],[(3,1)]]
    alphabet=4;source_file=BUILD/'test-source.bin';source_file.write_bytes(struct.pack('>I',alphabet)+sequences(src))
    count=0
    for family in FAMILIES:
        plans=[list(p) for p in baseplans]
        if family>=5:plans[-1]=[(0,1)]
        inp=BUILD/'test-input.bin';inp.write_bytes(input_blob(alphabet,src,tgt,plans,[(0,0,0,65500,0)]*len(src)))
        for coder in ['huffman','arithmetic']:
            for budget in [0,1024]:
                archive=BUILD/'test-pred.bin';dec=BUILD/'test-decoded.bin'
                subprocess.run([str(BUILD/'codec'),str(inp),str(archive),str(family),coder,str(budget),str(dec)],check=True,capture_output=True)
                assert read_sequences(dec.read_bytes())==tgt
                subprocess.run([str(BUILD/'codec'),'--decode',str(archive),str(source_file),str(dec)],check=True,capture_output=True)
                assert read_sequences(dec.read_bytes())==tgt
                count+=1
    (BUILD/'regression.json').write_text(json.dumps(dict(cases=count,passed=True),indent=2)+'\n')
    print('Regression:',count,'cases passed',flush=True)

def run_job(pair,view):
    base,target=pair.split('-'); loader=full if view=='full' else body
    a,b=loader(base),loader(target);folder=BUILD/(pair+'-'+view);folder.mkdir(parents=True,exist_ok=True)
    words=sorted(set(a['words'])|set(b['words']));assert len(words)+2<65536
    ids={w:i for i,w in enumerate(words)}
    source=[[ids[w] for w in c] for c in a['tokens']];expected=[[ids[w] for w in c] for c in b['tokens']]
    dictionary=m.front_dictionary(words);maps=sum(len(m.mapping_bytes(d['words'],words)[0]) for d in [a,b])
    shared=total(a)+total(b)-a['dictionary_bytes']-b['dictionary_bytes']+len(dictionary)+maps
    (folder/'dictionary.bin').write_bytes(dictionary)
    # Keep all original dictionary, normalization/search, spelling cache and metadata bytes.
    # Replace only the target grammar/prune/Huffman/payload/chapter-record components.
    constant=shared-sum(b['direct_sizes'])-b['direct_model_bytes']-4*len(b['rules'])-b['pruning_bytes']-16*len(expected)
    source_file=folder/'source.bin';source_file.write_bytes(struct.pack('>I',len(words))+sequences(source))
    expected_file=folder/'expected.bin';expected_file.write_bytes(sequences(expected))
    bounds=records(target)
    if view=='body':bounds=[(0,0,0,r[3],len(encode_native(''.join(tokens)))) for r,tokens in zip(bounds,b['tokens'])]
    inputs={}
    for copy,name in [(False,'aligned'),(True,'edit')]:
        plans=[actions(x,y,copy) for x,y in zip(a['tokens'],b['tokens'])]
        path=folder/(name+'-input.bin');path.write_bytes(input_blob(len(words),source,expected,plans,bounds));inputs[name]=path
    checkpoint=folder/'results.json'
    fingerprint=digest((a['key']+b['key']+digest((HERE/'codec.cpp').read_bytes())+digest(Path(__file__).read_bytes())+digest((HERE.parents[1]/'context_codec.cpp').read_bytes())).encode())
    prior=json.loads(checkpoint.read_text()) if checkpoint.exists() else {}
    results=prior.get('candidates',{}) if prior.get('fingerprint')==fingerprint else {}
    def save():
        report=dict(pair=pair,view=view,fingerprint=fingerprint,source_sha256={base:a['source_sha256'],target:b['source_sha256']},
            baseline_container_sha256={base:a['production_sha256'],target:b['production_sha256']},independent_bytes=total(a)+total(b),
            base_bytes=total(a),shared_bytes=shared,shared_dictionary_bytes=len(dictionary),map_bytes=maps,
            retained_bytes=constant,search_bytes=a['search_bytes']+b['search_bytes'],union_words=len(words),
            target_chapters=len(expected),target_tokens=sum(map(len,expected)),target_native_bytes=b['native_bytes'],candidates=results)
        checkpoint.write_text(json.dumps(report,indent=2)+'\n')
    for family,name in FAMILIES.items():
        budgets=[0] if family in [0,6] else BUDGETS
        for budget in budgets:
            for coder in ['huffman','arithmetic']:
                key=f'{name}-{budget}-{coder}'
                if key in results:continue
                print(pair,view,key,flush=True)
                archive=folder/(key+'.bin');decoded=folder/(key+'-decoded.bin')
                inp=inputs['edit' if family>=5 else 'aligned']
                completed=subprocess.run([str(BUILD/'codec'),str(inp),str(archive),str(family),coder,str(budget),str(decoded)],check=True,capture_output=True,text=True)
                result=json.loads(completed.stdout)
                # Separate process: source and saved model only, without the target oracle.
                subprocess.run([str(BUILD/'codec'),'--decode',str(archive),str(source_file),str(decoded)],check=True,capture_output=True)
                assert decoded.read_bytes()==expected_file.read_bytes()
                actual=read_sequences(decoded.read_bytes())
                hashes=[digest(encode_native(''.join(words[i] for i in seq))) for seq in actual]
                assert hashes==b['chapter_hashes']
                result.update(total_bytes=constant+result['bytes'],artifact_sha256=digest(archive.read_bytes()),
                    native_chapter_hashes_sha256=digest(''.join(hashes).encode()),coder=coder,family=name,budget=budget)
                results[key]=result;save()
    # Identical framing for seeded/unseeded byte compressor controls.
    for seeded in [False,True]:
        key='zlib-source-dictionary' if seeded else 'zlib-independent'
        if key in results:continue
        payload=bytearray();index=bytearray();hashes=[]
        for ac,bc,bound in zip(a['tokens'],b['tokens'],bounds):
            raw=encode_native(''.join(bc));seed=encode_native(''.join(ac))[-32768:]
            kw=dict(level=9,wbits=-15)
            if seeded and seed:kw['zdict']=seed
            encoder=zlib.compressobj(**kw);encoded=encoder.compress(raw)+encoder.flush()
            decoder=zlib.decompressobj(wbits=-15,**({'zdict':seed} if seeded and seed else {}))
            reconstructed=decoder.decompress(encoded)+decoder.flush();assert decoder.eof and reconstructed==raw
            index.extend(struct.pack('>IIIHH',len(payload),len(encoded),len(bc),bound[3],bound[4]));payload.extend(encoded);hashes.append(digest(reconstructed))
        header=struct.pack('>8sIII',b'BWZDICT1',int(seeded),len(expected),len(payload)).ljust(64,b'\0')
        archive=header+index+payload;(folder/(key+'.bin')).write_bytes(archive)
        results[key]=dict(bytes=len(archive),total_bytes=constant+len(archive),model_bytes=0,payload_bytes=len(payload),
            context_bytes=0,contexts=0,verified_chapters=len(expected),artifact_sha256=digest(archive),
            native_chapter_hashes_sha256=digest(''.join(hashes).encode()),family=key,coder='deflate',budget=0)
        save()
    # Matched production phrase-Huffman delta baseline, including body-only streams.
    if 'run-delta' not in results:
        operations=[m.align(x,y,'verse') for x,y in zip(a['tokens'],b['tokens'])]
        table,encoded,counts=m.delta(a,b,operations,'runs')
        blob=struct.pack('>II',len(table),len(encoded))+table+b''.join(struct.pack('>II',c,len(e))+e for c,e in zip(counts,encoded))
        (folder/'run-delta.bin').write_bytes(blob)
        cost=shared-sum(b['direct_sizes'])-b['direct_model_bytes']+sum(map(len,encoded))+len(table)
        results['run-delta']=dict(total_bytes=cost,model_bytes=len(table),payload_bytes=sum(map(len,encoded)),
            verified_chapters=len(expected),artifact_sha256=digest(blob),family='run-delta',coder='huffman',budget=0)
        if view=='full':
            old=json.loads((PARENT/'results.json').read_text())['pairs'][base+'->'+target]
            assert old['candidates']['runs']['pure_bytes']==cost
            assert old['candidates']['runs']['artifact_sha256']==digest(blob)
        save()
    save();print('Complete',pair,view,flush=True)

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--compile',action='store_true');ap.add_argument('--test',action='store_true')
    ap.add_argument('--prepare',action='store_true');ap.add_argument('--version',choices=['KJV','NKJV','ESV','NASB'])
    ap.add_argument('--pair',choices=['KJV-NKJV','ESV-NASB']);ap.add_argument('--view',choices=['full','body'],default='full')
    args=ap.parse_args();BUILD.mkdir(parents=True,exist_ok=True)
    if args.compile:compile_codec()
    if args.test:regression()
    if args.prepare:
        for v in ([args.version] if args.version else ['KJV','NKJV','ESV','NASB']):
            print('Prepare',v,flush=True);body(v)
    if args.pair:run_job(args.pair,args.view)
if __name__=='__main__':main()

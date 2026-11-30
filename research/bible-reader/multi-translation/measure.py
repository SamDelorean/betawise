#!/usr/bin/env python3
"""Host-only, exact-byte multi-translation storage experiment. No target UI changes."""
import sys, json, struct, hashlib, argparse, difflib, pickle, itertools, time
from pathlib import Path
from collections import Counter, defaultdict
ROOT = Path(__file__).resolve().parents[3]
APP = ROOT / 'applets/BibleWise'
sys.path.insert(0, str(APP))
from compress_text import (build_container, front_dictionary, pack_symbols, unpack_symbols,
                           huffman_lengths, canonical_codes, TOKEN)
from build_index import build_index, grammar_summaries
from convert_source import read_corpus, encode_native
from format_data import read_formatting, inline_formatting, inline_headings, native_chapter_capacities
VERSIONS = ['KJV','NKJV','ESV','NIV','NASB','CSB']

def research_inline_formatting(data):
    """Encode combined source style/next-atom layout as atomic three-byte tokens.

    Controls precede separators so the dictionary retains its leading-space
    words. State bytes are nonzero, allowing ordinary front-dictionary storage.
    Removing controls reconstructs the exact searchable heading/body stream.
    """
    blocks = []
    chapters = []
    original = inline_headings(data)
    for atoms, headings, plain in zip(data['atoms'], data['headings'], original):
        titles = defaultdict(list)
        for position, level, title in headings:
            titles[position].append((level, title))
        tokens = []
        style = 0
        for index, atom in enumerate(atoms):
            # Preserve empty canonical verse slots absent from the atom list.
            gap = atom['verse'] - (atoms[index-1]['verse'] if index else 1)
            separator = ('\n' * gap if atom['first'] else ' ') if index else '\n' * gap
            if index in titles:
                tokens.extend(TOKEN.findall(separator))
                separator = ''
                for level, title in titles[index]:
                    tokens.extend(TOKEN.findall(chr(3) + chr(16 | level) + title + chr(4)))
            source_style = atom['style'] & 7
            layout = atom['layout']
            default = data['default_layout'] if atom['first'] else 0
            if source_style != style or layout != default:
                if not 0 <= layout <= 126:
                    raise ValueError('Layout exceeds inline control range')
                tokens.append(chr(2) + chr(16 | source_style) + chr(layout + 1))
            style = source_style
            tokens.extend(TOKEN.findall(separator + atom['text']))
        tokens.extend(['\n'] * (plain.count(b'\n') - (atoms[-1]['verse'] if atoms else 0) + 1))
        for level, title in titles[len(atoms)]:
            tokens.extend(TOKEN.findall(chr(3) + chr(16 | level) + title + chr(4)))
        if encode_native(''.join(t for t in tokens if not t.startswith(chr(2)))) != plain:
            raise ValueError('Inline controls changed the searchable source')
        chapters.append(tokens)
        blocks.append(encode_native(''.join(tokens)))
    return blocks, chapters


def sha(b): return hashlib.sha256(b).hexdigest()
def varint(n):
    out = bytearray()
    while n >= 128:
        out.append((n & 127) | 128); n >>= 7
    out.append(n)
    return bytes(out)

def mapping_bytes(local, union):
    """Seekable blocks of 16: offset32, absolute16, zigzag ULEB128 gaps."""
    ids={w:i for i,w in enumerate(union)}
    values=[ids[w] for w in local]
    offsets=bytearray(); body=bytearray(); recovered=[]
    for start in range(0,len(values),16):
        offsets.extend(struct.pack('>I',len(body)))
        block=values[start:start+16]
        body.extend(struct.pack('>H',block[0])); previous=block[0]
        for n in block[1:]:
            gap=n-previous; body.extend(varint(2*gap if gap>=0 else -2*gap-1)); previous=n
    # Decode independently via the serialized offsets, including dictionary order swaps.
    for bi in range((len(values)+15)//16):
        pos=struct.unpack_from('>I',offsets,4*bi)[0]
        previous=struct.unpack_from('>H',body,pos)[0]; pos+=2; recovered.append(previous)
        for _ in range(min(15,len(values)-16*bi-1)):
            n=0; shift=0
            while True:
                v=body[pos]; pos+=1; n|=(v&127)<<shift; shift+=7
                if v<128: break
            gap=-(n//2)-1 if n&1 else n//2
            previous+=gap; recovered.append(previous)
    assert recovered==values
    compressed=bytes(offsets+body)
    fixed=struct.pack('>'+str(len(values))+'H',*values)
    return (compressed,'block16') if len(compressed)<len(fixed) else (fixed,'fixed16')


def corpus(version, out):
    # Cache is diagnostic only; key includes all production builder sources and source JSON.
    key = sha(b''.join(p.read_bytes() for p in sorted(APP.glob('*.py'))) +
              (APP / f'upstream/data/{version.lower()}/{version.lower()}.json').read_bytes() +
              (APP / 'upstream/data/books.json').read_bytes())
    cache = out / (version + '.pickle')
    if cache.exists():
        data = pickle.loads(cache.read_bytes())
        if data['key'] == key:
            if 'direct_model_bytes' not in data:
                data['direct_model_bytes']=struct.unpack_from('>I',(out/(version+'-container.bin')).read_bytes(),20)[0]
            return data
    fmt = read_formatting(version.lower(), APP / 'upstream')
    blocks, tokens = research_inline_formatting(fmt)
    books, source = read_corpus(APP / 'upstream', version.lower())
    meta = []; first = 0
    for book in books:
        meta.append([book['name'], first, len(book['chapters'])]); first += len(book['chapters'])
    image, words = build_container(blocks, meta, native_chapter_capacities(fmt), tokens, fmt['default_layout'])
    index, vocab = build_index(inline_headings(fmt), words)
    pruning = grammar_summaries(words, image)
    ms, nw, ds, hs, nc, _, nr, _ = struct.unpack_from('>8I', image, 8)
    off = 64 + ms + ds + hs
    rules = [struct.unpack_from('>HH', image, off + 4*i) for i in range(nr)]
    off += nr*4
    records = [struct.unpack_from('>IIIHH', image, off+16*i) for i in range(nc)]
    payload = off + 16*nc
    data = dict(key=key, source_sha256=sha(source.read_bytes()), words=words, tokens=tokens,
                rules=rules, dictionary_bytes=ds, container_bytes=len(image),
                direct_sizes=[r[1] for r in records], direct_model_bytes=hs, search_bytes=len(index),
                pruning_bytes=len(pruning), verses_bytes=2*nc, vocabulary=vocab,
                chapter_hashes=[sha(b) for b in blocks], native_bytes=sum(map(len,blocks)),
                production_sha256=sha(image))
    cache.write_bytes(pickle.dumps(data))
    (out/(version+'-container.bin')).write_bytes(image)
    (out/(version+'-search.bin')).write_bytes(index)
    return data

def phrase(sequence, data):
    # Replay the production grammar's simultaneous 128-pair rounds on literal runs.
    if len(sequence)<2: return sequence
    cache=data.setdefault('_phrase_cache',{})
    key=tuple(sequence)
    if key in cache: return cache[key]
    if '_pair_rounds' not in data:
        data['_pair_rounds'] = [
            {tuple(p):len(data['words'])+i for i,p in
             enumerate(data['rules'][start:start+128], start)}
            for start in range(0,len(data['rules']),128)]
    if '_pair_info' not in data:
        data['_pair_info']={pair:(round_id,sym) for round_id,mapping in enumerate(data['_pair_rounds'])
                            for pair,sym in mapping.items()}
        assert len(data['_pair_info'])==len(data['rules'])
    info=data['_pair_info']; current=0
    while len(sequence)>1:
        candidates=[entry for pair in zip(sequence,sequence[1:])
                    if (entry:=info.get(pair)) is not None and entry[0]>=current]
        if not candidates: break
        round_id=min(r for r,sym in candidates)
        mapping=data['_pair_rounds'][round_id]
        result=[]; i=0
        while i<len(sequence):
            sym=mapping.get(tuple(sequence[i:i+2]))
            if sym is None: result.append(sequence[i]); i+=1
            else: result.append(sym); i+=2
        sequence=result; current=round_id+1
    if len(cache)<200000: cache[key]=sequence
    return sequence

def expand(sequence, data):
    result=[]; n=len(data['words'])
    for sym in sequence:
        stack=[sym]
        while stack:
            s=stack.pop()
            if s<n: result.append(data['words'][s])
            else: a,b=data['rules'][s-n]; stack.extend([b,a])
    return result

def model(streams):
    counts=Counter(s for stream in streams for s in stream)
    symbols=sorted(counts)
    lengths=huffman_lengths({i:counts[s] for i,s in enumerate(symbols)})
    if len(symbols)==1: lengths={0:1}
    codes0=canonical_codes([lengths[i] for i in range(len(symbols))])
    codes={s:codes0[i] for i,s in enumerate(symbols)}
    # Serialized descriptors: kind byte + varint operand, code length byte.
    table=struct.pack('>I',len(symbols))+b''.join(bytes([s[0]])+varint(s[1])+bytes([lengths[i]])
                                              for i,s in enumerate(symbols))
    return table,codes

def delta(base, target, operations, mode):
    ids={w:i for i,w in enumerate(target['words'])}
    streams=[]
    # Commands: 0 COPY, 1 SKIP, 2 literal grammar terminal, 3 run-length byte.
    for a,b,ops in zip(base['tokens'],target['tokens'],operations):
        stream=[]; reconstructed=[]; pos=0
        for kind,i,j,k,l in ops:
            if kind=='equal':
                n=j-i
                if mode=='runs': stream.append((0,n))
                else: stream.extend([(0,0)]+[(3,x) for x in varint(n)])
                reconstructed.extend(a[pos:pos+n]); pos+=n
            else:
                if j>i:
                    n=j-i
                    if mode=='runs': stream.append((1,n))
                    else: stream.extend([(1,0)]+[(3,x) for x in varint(n)])
                    pos+=n
                if l>k:
                    seq=phrase([ids[w] for w in b[k:l]],target)
                    stream.extend((2,s) for s in seq)
                    reconstructed.extend(expand(seq,target))
        assert pos==len(a) and reconstructed==b
        streams.append(stream)
    table,codes=model(streams)
    encoded=[pack_symbols(s,codes) for s in streams]
    # Decode saved Huffman bytes, interpret commands, compare exact native chapter bytes.
    for a,b,stream,raw in zip(base['tokens'],target['tokens'],streams,encoded):
        decoded=unpack_symbols(raw,codes,len(stream)); assert decoded==stream
        result=[]; pos=0; i=0
        while i<len(decoded):
            kind,n=decoded[i]; i+=1
            if kind==2: result.extend(expand([n],target)); continue
            if mode!='runs':
                n=0; shift=0
                while True:
                    tag,v=decoded[i]; i+=1; assert tag==3
                    n|=(v&127)<<shift; shift+=7
                    if v<128: break
            if kind==0: result.extend(a[pos:pos+n])
            pos+=n
        assert pos==len(a) and encode_native(''.join(result))==encode_native(''.join(b))
    return table,encoded,[len(s) for s in streams]

def align(a,b,kind):
    if kind=='chapter': return difflib.SequenceMatcher(None,a,b,autojunk=False).get_opcodes()
    def slices(tokens):
        starts=[0]+[i+1 for i,t in enumerate(tokens) if t=='\n']
        if starts[-1]!=len(tokens): starts.append(len(tokens))
        return list(zip(starts,starts[1:]))
    aa,bb=slices(a),slices(b)
    # Tail headings may create an extra segment after the final canonical newline.
    while len(aa)<len(bb): aa.append((len(a),len(a)))
    while len(bb)<len(aa): bb.append((len(b),len(b)))
    result=[]
    for (i,j),(k,l) in zip(aa,bb):
        for tag,x,y,u,v in difflib.SequenceMatcher(None,a[i:j],b[k:l],autojunk=False).get_opcodes():
            op=(tag,i+x,i+y,k+u,k+v)
            if result and result[-1][0]==tag and result[-1][2]==op[1] and result[-1][4]==op[3]:
                old=result.pop(); op=(tag,old[1],op[2],old[3],op[4])
            result.append(op)
    return result


def main():
    ap=argparse.ArgumentParser(); ap.add_argument('--output',type=Path,default=Path(__file__).parent/'build')
    ap.add_argument('--alignment',choices=['verse','chapter'],default='verse')
    ap.add_argument('--shards',type=int,default=1)
    ap.add_argument('--shard',type=int,default=0)
    args=ap.parse_args();
    if not 0<=args.shard<args.shards: ap.error('shard must be in [0, shards)')
    out=args.output; out.mkdir(parents=True,exist_ok=True)
    all_data={}
    for v in VERSIONS:
        print('Corpus',v,flush=True); all_data[v]=corpus(v,out)
    baseline={v:d['container_bytes']+d['search_bytes']+d['pruning_bytes']+d['verses_bytes'] for v,d in all_data.items()}
    def shared(vs):
        words=sorted(set(w for v in vs for w in all_data[v]['words']))
        assert len(words)<65536
        dictionary=len(front_dictionary(words))
        # Each translation keeps local terminals: 16-bit local-to-union mapping.
        maps=0
        for v in vs:
            data,kind=mapping_bytes(all_data[v]['words'],words)
            maps+=len(data)
            (out/('-'.join(vs)+'-'+v+'-map-'+kind+'.bin')).write_bytes(data)
        (out/('-'.join(vs)+'-dictionary.bin')).write_bytes(front_dictionary(words))
        return sum(baseline[v]-all_data[v]['dictionary_bytes'] for v in vs)+dictionary+maps, dictionary,maps,len(words)
    fingerprint=sha(''.join(all_data[v]['key'] for v in VERSIONS).encode()+('codec3-'+args.alignment).encode())
    checkpoint=out/'pair-checkpoint.json'
    if args.shards>1:
        worker_checkpoint=out/f'pair-checkpoint-{args.shard}.json'
        if worker_checkpoint.exists(): checkpoint=worker_checkpoint
    prior=json.loads(checkpoint.read_text()) if checkpoint.exists() else {}
    if args.shards>1: checkpoint=out/f'pair-checkpoint-{args.shard}.json'
    results=prior.get('pairs',{}) if prior.get('inputs')==fingerprint else {}
    saved={tuple(k.split('->')):max(0,p['shared_bytes']-p['candidates'][p['best_delta']]['bytes'])
           for k,p in results.items()}
    for pair_number,(av,bv) in enumerate(itertools.combinations(VERSIONS,2)):
        if pair_number%args.shards!=args.shard: continue
        if av+'->'+bv in results and bv+'->'+av in results: continue
        print('Diff',av,bv,flush=True)
        a,b=all_data[av],all_data[bv]
        ops=[align(x,y,args.alignment) for x,y in zip(a['tokens'],b['tokens'])]
        reverse=[[({'equal':'equal','replace':'replace','delete':'insert','insert':'delete'}[k],l,m,i,j)
                  for k,i,j,l,m in ch] for ch in ops]
        common,db,mb,nw=shared([av,bv])
        for base,target,operations in [(av,bv,ops),(bv,av,reverse)]:
            if base+'->'+target in results: continue
            d=all_data[target]; candidates={}
            for mode in ['runs','varint']:
                table,encoded,counts=delta(all_data[base],d,operations,mode)
                # Existing 16-byte chapter records hold either stream's offset/length/count.
                # Hybrid uses a mode bitmap and retains the target direct model.
                flags=(len(encoded)+7)//8
                payload=sum(min(len(e),n) for e,n in zip(encoded,d['direct_sizes']))
                hybrid=common-sum(d['direct_sizes'])+payload+flags+len(table)
                # Pure delta drops the unused target direct Huffman model and mode bitmap.
                pure=common-sum(d['direct_sizes'])-d['direct_model_bytes']+sum(map(len,encoded))+len(table)
                candidates[mode]=dict(bytes=min(hybrid,pure),hybrid_bytes=hybrid,pure_bytes=pure,
                    layout='pure' if pure<hybrid else 'hybrid',model_bytes=len(table),
                    record_bytes=0 if pure<hybrid else flags,hybrid_mode_bytes=flags,
                    payload_bytes=sum(map(len,encoded)) if pure<hybrid else payload,hybrid_payload_bytes=payload,
                    delta_chapters=len(encoded) if pure<hybrid else sum(len(e)<n for e,n in zip(encoded,d['direct_sizes'])),
                    hybrid_delta_chapters=sum(len(e)<n for e,n in zip(encoded,d['direct_sizes'])),
                    unhybrid_payload_bytes=sum(map(len,encoded)),validated_chapters=len(encoded))
                path=out/f'{base}-{target}-{mode}.bin'
                # Save model, count/length records, every delta stream (including unused candidates).
                blob=struct.pack('>II',len(table),len(encoded))+table+b''.join(struct.pack('>II',c,len(e))+e for c,e in zip(counts,encoded))
                path.write_bytes(blob)
                candidates[mode]['artifact_sha256']=sha(blob)
            best=min(candidates,key=lambda k:candidates[k]['bytes'])
            key=base+'->'+target
            results[key]=dict(independent_bytes=baseline[base]+baseline[target],shared_bytes=common,
                shared_dictionary_bytes=db,local_map_bytes=mb,union_terminals=nw,candidates=candidates,
                best_delta=best,best_bytes=min(baseline[base]+baseline[target],common,candidates[best]['bytes']),
                copied_tokens=sum(j-i for ch in operations for kind,i,j,k,l in ch if kind=='equal'),
                target_tokens=sum(map(len,d['tokens'])))
            saved[base,target]=max(0,common-candidates[best]['bytes'])
            print(key, 'shared',common,'best',results[key]['best_bytes'],flush=True)
            checkpoint.write_text(json.dumps(dict(inputs=fingerprint,pairs=results),indent=2)+'\n')
    bundles=[]
    for n in (range(2,7) if args.shards==1 else []):
        for vs in itertools.combinations(VERSIONS,n):
            common,db,mb,nw=shared(vs)
            # Star only: no translation needs more than one base decode; no chains.
            bestbase=max(vs,key=lambda base:sum(saved.get((base,t),0) for t in vs if t!=base))
            total=min(sum(baseline[v] for v in vs),common-sum(saved.get((bestbase,t),0) for t in vs if t!=bestbase))
            bundles.append(dict(versions=list(vs),base=bestbase,independent_bytes=sum(baseline[v] for v in vs),
                shared_bytes=common,best_bytes=total,union_terminals=nw,
                base_bytes={base:min(sum(baseline[v] for v in vs),common-sum(saved.get((base,t),0) for t in vs if t!=base)) for base in vs}))
    public={v:{k:d[k] for k in ['source_sha256','production_sha256','container_bytes','dictionary_bytes',
        'search_bytes','pruning_bytes','verses_bytes','vocabulary','native_bytes','direct_model_bytes']}|{'total_bytes':baseline[v],
        'terminals':len(d['words']),'input_sha256':d['key']} for v,d in all_data.items()}
    report=dict(schema=1,alignment=args.alignment,script_sha256=sha(Path(__file__).read_bytes()),translations=public,pairs=results,bundles=bundles)
    if args.shards==1:
        import sys;sys.path.insert(0,str(Path(__file__).resolve().parent.parent))
        from compact_results import publish
        publish(Path(__file__).resolve().parent,report)
    else:(out/f'worker-{args.shard}.json').write_text(json.dumps(report,indent=2)+'\n')
    print('Complete',flush=True)
if __name__=='__main__': main()

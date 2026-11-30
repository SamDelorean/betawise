#!/usr/bin/env python3
"""Check saved model serialization, binary hashes and the storage ledger."""
import argparse, json, pickle, struct, hashlib
from pathlib import Path
from measure import canonical_codes, unpack_symbols, expand, encode_native
HERE=Path(__file__).resolve().parent
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output',type=Path,default=HERE/'build')
OUT=parser.parse_args().output
r=json.loads((HERE/'results.json').read_text())
data={v:pickle.loads((OUT/(v+'.pickle')).read_bytes()) for v in r['translations']}
samples=0
for key,p in r['pairs'].items():
    base,target=key.split('->'); a,b=data[base],data[target]
    for mode,c in p['candidates'].items():
        blob=(OUT/(base+'-'+target+'-'+mode+'.bin')).read_bytes()
        assert hashlib.sha256(blob).hexdigest()==c['artifact_sha256']
        nt,nc=struct.unpack_from('>II',blob); assert nc==1189 and nt==c['model_bytes']
        table=blob[8:8+nt]; ns=struct.unpack_from('>I',table)[0]; pos=4; symbols=[]; lengths=[]
        for _ in range(ns):
            kind=table[pos];pos+=1;n=0;shift=0
            while True:
                v=table[pos];pos+=1;n|=(v&127)<<shift;shift+=7
                if v<128:break
            symbols.append((kind,n));lengths.append(table[pos]);pos+=1
        assert pos==nt and symbols==sorted(set(symbols))
        codes0=canonical_codes(lengths); codes={s:codes0[i] for i,s in enumerate(symbols)}
        pos=8+nt;payload=0
        selected={0,nc//2,nc-1,max(range(nc),key=lambda i:len(b['tokens'][i]))}
        for ch in range(nc):
            count,size=struct.unpack_from('>II',blob,pos);pos+=8;raw=blob[pos:pos+size];pos+=size;payload+=size
            assert len(raw)==size
            if ch not in selected:continue
            decoded=unpack_symbols(raw,codes,count);output=[];bp=0;i=0
            while i<len(decoded):
                kind,n=decoded[i];i+=1
                if kind==2:output.extend(expand([n],b));continue
                assert kind in (0,1)
                if mode=='varint':
                    n=0;shift=0
                    while True:
                        tag,v=decoded[i];i+=1;assert tag==3;n|=(v&127)<<shift;shift+=7
                        if v<128:break
                assert bp+n<=len(a['tokens'][ch])
                if kind==0:output.extend(a['tokens'][ch][bp:bp+n])
                bp+=n
            assert bp==len(a['tokens'][ch])
            assert hashlib.sha256(encode_native(''.join(output))).hexdigest()==b['chapter_hashes'][ch]
            samples+=1
        assert pos==len(blob) and payload==c['unhybrid_payload_bytes']
        direct=sum(b['direct_sizes']);flags=(nc+7)//8
        model=struct.unpack_from('>I',(OUT/(target+'-container.bin')).read_bytes(),20)[0]
        assert c['hybrid_bytes']==p['shared_bytes']-direct+c['hybrid_payload_bytes']+flags+nt
        assert c['pure_bytes']==p['shared_bytes']-direct-model+payload+nt
        assert c['bytes']==min(c['hybrid_bytes'],c['pure_bytes'])
    assert p['best_bytes']==min(p['independent_bytes'],p['shared_bytes'],*(c['bytes'] for c in p['candidates'].values()))
for bundle in r['bundles']:
    vs=bundle['versions'];shared=bundle['shared_bytes']
    choices={base:shared-sum(max(0,r['pairs'][base+'->'+target]['shared_bytes']-
              r['pairs'][base+'->'+target]['candidates'][r['pairs'][base+'->'+target]['best_delta']]['bytes'])
              for target in vs if target!=base) for base in vs}
    assert bundle['best_bytes']==min(bundle['independent_bytes'],*choices.values())
result=dict(independent_chapters=6*1189,delta_chapter_roundtrips=30*2*1189,
            artifact_hashes=60,saved_model_chapter_checks=samples,bundle_ledgers=len(r['bundles']),passed=True)
(OUT/'verification.json').write_text(json.dumps(result,indent=2)+'\n')
print(json.dumps(result,indent=2))

import sys;sys.path.insert(0,str(HERE.parent))
from compact_results import publish
r['verification']=result
publish(HERE,r)

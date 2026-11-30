#!/usr/bin/env python3
"""Verify retained binaries and independently repeat each winning predictor."""
import concurrent.futures,hashlib,json,pickle,struct,subprocess,zlib
from pathlib import Path
import measure as driver
HERE=Path(__file__).resolve().parent
BUILD=HERE/'build'

def sha(b):return hashlib.sha256(b).hexdigest()
def dictionary(blob,n):
    blocks=(n+15)//16;start=4*blocks;words=[]
    for block in range(blocks):
        pos=start+struct.unpack_from('>I',blob,4*block)[0];previous=b''
        for _ in range(min(16,n-len(words))):
            prefix=blob[pos];pos+=1;end=blob.index(0,pos);assert prefix<=len(previous)
            previous=previous[:prefix]+blob[pos:end];words.append(previous);pos=end+1
    assert pos==len(blob);return words

def verify_case(folder):
    r=json.loads((folder/'results.json').read_text());assert len(r['candidates'])==47
    base,target=r['pair'].split('-');data=driver.full if r['view']=='full' else driver.body
    original=data(target);a=data(base)
    words=dictionary((folder/'dictionary.bin').read_bytes(),r['union_words'])
    expected=(folder/'expected.bin').read_bytes();expected_hash=sha(expected)
    chapters=driver.read_sequences(expected)
    native=[b''.join(words[i] for i in ch) for ch in chapters]
    assert [sha(b) for b in native]==original['chapter_hashes']
    (folder/'expected-native.bin').write_bytes(struct.pack('>I',len(native))+b''.join(struct.pack('>I',len(b))+b for b in native))
    predictions=0;zchecks=0;archives=0
    for name,c in r['candidates'].items():
        blob=(folder/(name+'.bin')).read_bytes();assert sha(blob)==c['artifact_sha256'];archives+=1
        assert c['verified_chapters']==1189
        if name.startswith('zlib-'):
            assert r['retained_bytes']+len(blob)==c['total_bytes']
            seeded,nc,payload=struct.unpack_from('>III',blob,8);assert nc==1189 and len(blob)==64+16*nc+payload
            for i,(source,target_bytes) in enumerate(zip(a['tokens'],native)):
                offset,size,count,capacity,raw=struct.unpack_from('>IIIHH',blob,64+16*i)
                seed=driver.encode_native(''.join(source))[-32768:]
                decoder=zlib.decompressobj(wbits=-15,**({'zdict':seed} if seeded and seed else {}))
                data=blob[64+16*nc+offset:64+16*nc+offset+size]
                assert decoder.decompress(data)+decoder.flush()==target_bytes and decoder.eof
                zchecks+=1
        elif name=='run-delta':
            assert c['total_bytes']==r['shared_bytes']-sum(original['direct_sizes'])-original['direct_model_bytes']+c['model_bytes']+c['payload_bytes']
        else:
            assert sha((folder/(name+'-decoded.bin')).read_bytes())==expected_hash
            assert r['retained_bytes']+len(blob)==c['total_bytes']
            assert struct.unpack_from('>I',blob,24)[0]==c['model_bytes']
            assert len(blob)==64+c['model_bytes']+20*1189+c['payload_bytes']
            predictions+=1
    # Retrain/re-encode the winner into a new file; compare every byte and decode again.
    name,c=min(((n,c) for n,c in r['candidates'].items() if c['family'] in ['aligned-source','aligned-mixed','edit-mixed']),key=lambda item:item[1]['total_bytes'])
    family=next(i for i,n in driver.FAMILIES.items() if n==c['family'])
    inp=folder/('edit-input.bin' if family>=5 else 'aligned-input.bin')
    archive=folder/'best-repeat.bin';decoded=folder/'best-repeat-decoded.bin'
    subprocess.run([str(BUILD/'codec'),str(inp),str(archive),str(family),c['coder'],str(c['budget']),str(decoded)],check=True,capture_output=True)
    assert sha(archive.read_bytes())==c['artifact_sha256']
    subprocess.run([str(BUILD/'codec'),'--decode',str(archive),str(folder/'source.bin'),str(decoded)],check=True,capture_output=True)
    assert decoded.read_bytes()==expected
    return dict(case=folder.name,artifacts=archives,prediction_archives=predictions,standalone_prediction_chapters=predictions*1189,
        saved_zlib_chapters=zchecks,delta_chapters=1189,deterministic_repeat_sha256=c['artifact_sha256'],passed=True)

if __name__=='__main__':
    folders=[BUILD/(p+'-'+v) for p in ['KJV-NKJV','ESV-NASB'] for v in ['full','body']]
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:results=list(pool.map(verify_case,folders))
    out=dict(regression=json.loads((BUILD/'regression.json').read_text()),cases=results,
        artifacts=sum(r['artifacts'] for r in results),prediction_archives=sum(r['prediction_archives'] for r in results),
        standalone_prediction_chapters=sum(r['standalone_prediction_chapters'] for r in results),
        saved_zlib_chapters=sum(r['saved_zlib_chapters'] for r in results),delta_chapters=sum(r['delta_chapters'] for r in results),passed=True)
    (BUILD/'verification.json').write_text(json.dumps(out,indent=2)+'\n');print(json.dumps(out,indent=2))

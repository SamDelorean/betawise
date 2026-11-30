#!/usr/bin/env python3
"""Merge independent measurement shards and verify their retained binary hashes.

Also upgrade the initial conservative chapter-table accounting, without altering
any measured model or payload. Run measure.py afterward to enumerate all bundles.
"""
import hashlib, json, pickle, struct
from pathlib import Path
HERE=Path(__file__).resolve().parent
OUT=HERE/'build'
VERSIONS=['KJV','NKJV','ESV','NIV','NASB','CSB']
data={v:pickle.loads((OUT/(v+'.pickle')).read_bytes()) for v in VERSIONS}
keys=''.join(data[v]['key'] for v in VERSIONS).encode()
pairs={}
for path in sorted(OUT.glob('pair-checkpoint-*.json')):
    worker=json.loads(path.read_text())
    assert worker['inputs'] in [hashlib.sha256(keys+('codec'+v+'-verse').encode()).hexdigest() for v in ['2','3']]
    for key,pair in worker['pairs'].items():
        if key in pairs: assert pairs[key]==pair, key
        pairs[key]=pair
assert len(pairs)==30, f'{len(pairs)}/30 directional pairs available'

def refine(pairs,artifact_dir):
    for key,pair in pairs.items():
        base,target=key.split('->');d=data[target]
        model_bytes=struct.unpack_from('>I',(OUT/(target+'-container.bin')).read_bytes(),20)[0]
        flags=(len(d['tokens'])+7)//8
        for mode,c in pair['candidates'].items():
            path=artifact_dir/(base+'-'+target+'-'+mode+'.bin')
            assert hashlib.sha256(path.read_bytes()).hexdigest()==c['artifact_sha256'],str(path)
            assert c['validated_chapters']==1189
            hybrid=pair['shared_bytes']-sum(d['direct_sizes'])+c.get('hybrid_payload_bytes',c['payload_bytes'])+flags+c['model_bytes']
            pure=pair['shared_bytes']-sum(d['direct_sizes'])-model_bytes+c['unhybrid_payload_bytes']+c['model_bytes']
            c.update(bytes=min(hybrid,pure),hybrid_bytes=hybrid,pure_bytes=pure,
                     layout='pure' if pure<hybrid else 'hybrid',record_bytes=0 if pure<hybrid else flags,
                     hybrid_mode_bytes=flags,hybrid_payload_bytes=c.get('hybrid_payload_bytes',c['payload_bytes']),
                     payload_bytes=c['unhybrid_payload_bytes'] if pure<hybrid else c.get('hybrid_payload_bytes',c['payload_bytes']),
                     hybrid_delta_chapters=c.get('hybrid_delta_chapters',c['delta_chapters']),
                     delta_chapters=1189 if pure<hybrid else c.get('hybrid_delta_chapters',c['delta_chapters']))
        best=min(pair['candidates'],key=lambda m:pair['candidates'][m]['bytes'])
        pair['best_delta']=best
        pair['best_bytes']=min(pair['independent_bytes'],pair['shared_bytes'],pair['candidates'][best]['bytes'])
refine(pairs,OUT)
fingerprint=hashlib.sha256(keys+b'codec3-verse').hexdigest()
(OUT/'pair-checkpoint.json').write_text(json.dumps(dict(inputs=fingerprint,pairs=pairs),indent=2)+'\n')
pilot_path=OUT/'chapter-pilot.json'
if pilot_path.exists():
    pilot=json.loads(pilot_path.read_text());refine(pilot,OUT/'chapter-pilot')
    pilot_path.write_text(json.dumps(pilot,indent=2)+'\n')
print('Verified 60 delta artifact hashes and merged all 30 directions.')

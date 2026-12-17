#!/usr/bin/env python3
"""Hash-pinned, read-only flash caller/ABI anchors. Does not invoke services."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WS = ROOT.parent
# call site -> target; each site was reviewed as code, not a raw byte hit.
CASES = {
    'as3000': dict(battery=0x4D23AC, calls={
        0x4D2548: 0x4C2ADC, 0x4C2AFE: 0x4C2B06,
        0x4C74AA: 0x4C3038, 0x4C306E: 0x4C2B5C,
        0x4C10D6: 0x4C2B06, 0x4C151A: 0x4C2B06,
        0x4C2114: 0x4C2B5C,
    }, thunk=0x4C2ADC, cookie=0x86E, program=0x4C2B06,
       erase=0x4C2B5C, worker=0x4C2BB2, worker_end=0x4C2D62),
    'neo_3_01': dict(battery=0x5D6410, calls={
        0x5D65AC: 0x5C28FE, 0x5C2920: 0x5C2928,
        0x5C6CFC: 0x5C2E84, 0x5C2EBA: 0x5C2986,
        0x5C0F7C: 0x5C2928, 0x5C13C0: 0x5C2928,
        0x5C1FBA: 0x5C2986,
    }, thunk=0x5C28FE, cookie=0x86A, program=0x5C2928,
       erase=0x5C2986, worker=0x5C29DC, worker_end=0x5C2BBE),
    'neo_3_15': dict(battery=0x427870, calls={
        0x427A0C: 0x412CF0, 0x412D12: 0x412D1A,
        0x426050: 0x422D56, 0x422D8A: 0x412CF0,
        0x417094: 0x4130CC, 0x4130E8: 0x412D78,
        0x4110DA: 0x412D1A, 0x41151E: 0x412D1A,
        0x41212C: 0x412D78, 0x412AD8: 0x412D1A,
        0x413132: 0x412D78,
    }, thunk=0x412CF0, cookie=0x892, program=0x412D1A,
       erase=0x412D78, worker=0x412DCE, worker_end=0x412EB4),
}


def Check():
    for r in json.loads((ROOT/'research/abi-audit/rom-inventory.json').read_text()):
        c = CASES[r['name']]
        b = (WS/r['path']).read_bytes()
        assert hashlib.sha256(b).hexdigest() == r['sha256']
        def Read(a, n):
            offset = a-r['base']
            assert 0 <= offset <= len(b)-n
            return b[offset:offset+n]
        def U32(a): return int.from_bytes(Read(a, 4), 'big')
        # Verify the actual original dispatch entry, not just slots.tsv names.
        entry = int.from_bytes(b[r['table_offset']+77*4:r['table_offset']+78*4], 'big')
        assert entry == c['battery'] == r['targets'][77]
        assert not {c['program'], c['erase'], c['thunk']} & set(r['targets'])
        for site, target in c['calls'].items():
            ins = Read(site, 2)
            if ins == b'\x4e\xb9': actual = U32(site+2)
            else:
                assert ins[0] == 0x61, (hex(site), ins.hex())
                disp = (int.from_bytes(Read(site+2, 2), 'big', signed=True)
                        if ins[1] == 0 else int.from_bytes(ins[1:], 'big', signed=True))
                actual = site+2+disp
            assert actual == target, (hex(site), hex(actual), hex(target))
        assert Read(c['thunk'], 10) == bytes.fromhex('23fcdeadf00d') + c['cookie'].to_bytes(4, 'big')
        # Program wrapper loads worker source and exclusive copy-end literals.
        source_offset = 4 if r['name'] == 'as3000' else 8
        assert Read(c['program']+source_offset, 2) == b'\x28\x7c'
        assert U32(c['program']+source_offset+2) == c['worker']
        assert Read(c['program']+source_offset+10, 2) == b'\x24\x7c'
        assert U32(c['program']+source_offset+12) == c['worker_end']
        if r['name'] == 'neo_3_15':
            assert r['targets'][174] == 0x425F42
            # A000 selector (rotated A0) is the final sparse-table key;
            # reverse-index table entry zero selects 426048.
            assert Read(0x425FC7, 1) == b'\xa0'
            assert int.from_bytes(Read(0x425F80, 2), 'big')+0x425F80 == 0x426048
            assert Read(0x4130F0, 6) == bytes.fromhex('33c0000009b0')
            assert Read(0x412FFE, 6) == bytes.fromhex('2c3900400000')
            # Query-only branch; a nonnull begin-output pointer selects erase.
            assert Read(0x413012, 4) == bytes.fromhex('4aaf003c')
            assert Read(0x4130D8, 8) == bytes.fromhex('485742a72f390000')
            assert Read(0x4130DC, 6) == bytes.fromhex('2f3900000e8a')
            assert Read(0x4130E2, 6) == bytes.fromhex('487900000490')
        mask = {'as3000':0x4D12C4,'neo_3_01':0x5D5310,'neo_3_15':0x426758}[r['name']]
        assert Read(mask, 8) == bytes.fromhex('40c0007c07004e75')
        assert Read(mask+8, 8) == bytes.fromhex('202f000446c04e75')
        print(f"PASS {r['name']}: original syscall entry, {len(c['calls'])} call edges, cookie and RAM-copy anchors")


if __name__ == '__main__': Check()

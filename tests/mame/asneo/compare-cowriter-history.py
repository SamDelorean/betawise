#!/usr/bin/env python3
"""Summarize deterministic history experiments; guest time, never host FPS.

Input: check-cowriter.py runs named final-{journal,inline}-{case}, and the
normal-linker footprint report size-comparison.json. No screenshots are read.
"""
import argparse
import hashlib
import json
from pathlib import Path
import statistics

ap = argparse.ArgumentParser()
ap.add_argument('evidence', type=Path)
ap.add_argument('--prefix',default='final')
a = ap.parse_args()
base = a.evidence.resolve()
report = {'sizes': json.loads((base/'size-comparison.json').read_text()),
          'acceptance': {}, 'benchmarks': {}, 'pressure': {}, 'typing': {},
          'timing_scope': 'Complete companion hook, including transaction preparation and commit; emulated guest milliseconds.',
          'counter_scope': 'shift_bytes is a legacy requested-shift estimate for h_insert/h_delete, including gap-local inserts that now avoid movement; it excludes native editor and formatter movement.'}

for engine in ('journal', 'inline'):
    cases = []
    for p in sorted(base.glob(f'{a.prefix}-{engine}-*/results.json')):
        checks = json.loads(p.read_text())
        cases.append({'case': p.parent.name, 'checkpoints': len(checks),
                      'exact_bitmaps': sum('bitmap' in c for c in checks),
                      'sha256': hashlib.sha256((p.parent/'artifacts/CoWriterBetaWise.OS3KApp').read_bytes()).hexdigest()})
    standard = {c['sha256'] for c in cases if not c['case'].endswith(('-budget', '-reject'))}
    assert len(standard) == 1, f'{engine}: mixed standard test builds'
    report['acceptance'][engine] = {'cases': cases,
        'checkpoints': sum(c['checkpoints'] for c in cases),
        'exact_bitmaps': sum(c['exact_bitmaps'] for c in cases)}
    raw = (base/f'{a.prefix}-{engine}-memory/history-02.bin').read_bytes()
    report['pressure'][engine] = {
        'retired_transactions': int.from_bytes(raw[8:12], 'big'),
        'pool_before_filler': int.from_bytes(raw[32:36], 'big'),
        'pool_after_filler': int.from_bytes(raw[36:40], 'big')}

for engine in ('journal', 'inline'):
    p=base/f'{a.prefix}-{engine}-typing'
    if not (p/'history-timings.json').exists(): continue
    pending=None;durations={}
    for point in json.loads((p/'history-timings.json').read_text()):
        if point['phase']==1: pending=point
        elif point['phase']==2:
            assert pending
            if pending['message']==0x1000001:
                durations.setdefault(pending['check'],[]).append(1000*(point['time']-pending['time']))
            pending=None
    report['typing'][engine]={str(i):{'cold_ms':times[0], 'median_warm_ms':statistics.median(times[1:]), 'max_warm_ms':max(times[1:]), 'warm_keys':len(times)-1} for i,times in durations.items()}

for engine in ('none', 'journal', 'inline'):
    folder = 'final-none-bench-v2' if engine == 'none' else f'{a.prefix}-{engine}-bench'
    p = base/folder
    if engine == 'none' and not (p/'history-timings.json').exists():
        continue  # Optional historical no-history bench; typing has its own baseline.
    points = json.loads((p/'history-timings.json').read_text())
    pending = None
    samples = []
    for point in points:
        if point['phase'] == 1:
            assert pending is None, 'nested/incomplete hook sample'
            pending = point
        elif point['phase'] == 2:
            assert pending is not None
            assert (pending['message'], pending['param']) == (point['message'], point['param'])
            samples.append((pending, 1000*(point['time']-pending['time'])))
            pending = None
        else:
            raise AssertionError('unknown timing phase')
    assert pending is None
    rows = []
    for i, check in enumerate(json.loads((p/'results.json').read_text()), 1):
        times = [ms for point, ms in samples if point['check'] == i]
        chars = [ms for point, ms in samples if point['check'] == i and point['message'] == 0x1000001]
        state = check['state']
        rows.append({'name': check['name'], 'hook_count': len(times),
                     'guest_ms_total': sum(times),
                     'char_guest_ms_median': statistics.median(chars) if chars else None,
                     'encoded_bytes_excluding_gap': state['length']-(state['gap_end']-state['gap_start'])})
    report['benchmarks'][engine] = rows

(base/'comparison.json').write_text(json.dumps(report, indent=2)+'\n')
print(json.dumps({'sizes': report['sizes'], 'pressure': report['pressure'],
                  'checks': {e: r['checkpoints'] for e, r in report['acceptance'].items()}}, indent=2))

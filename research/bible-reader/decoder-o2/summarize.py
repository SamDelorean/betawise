#!/usr/bin/env python3
import json,statistics,hashlib,subprocess
from pathlib import Path
P=Path(__file__).resolve().parent;B=P/'build';load=lambda p:json.loads(p.read_text());rows=[]
for opt in ['Os','O1','O2','O3','Oz']:
 source_opt='Os' if opt=='Oz' else opt
 if opt=='Oz':
  for t in ['release-','test-']:assert (B/t/'Os/BibleWise.OS3KApp').read_bytes()==(B/t/'Oz/BibleWise.OS3KApp').read_bytes()
 out=B/('neo-'+source_opt);checks=load(out/'checks.json');times=load(out/'timings.json');validation=load(out/'results.json')
 assert validation['status']=='passed' and validation['checkpoints']==13
 assert 'FAIL BibleWise' not in (out/'mame.log').read_text()
 assert 'PASS BibleWise suite' in (out/'mame.log').read_text()
 for i,c in enumerate(checks,1):
  if i==1:continue # Cold startup has a different font/setup path; use matched reloads.
  events=[x for x in times if x['check']==i]
  first=next(j for j,x in enumerate(events) if x['phase']==1)
  start=events[first]['time'];events=events[first+1:]
  a=next(x['time'] for x in events if x['phase']==3);b=next(x['time'] for x in events if x['phase']==2)
  six=next(j for j,x in enumerate(events) if x['phase']==6)
  ready=next(x['time'] for x in events[six+1:] if x['phase']==712)
  data=(out/f'chapter-{i:02}.bin').read_bytes()
  rows.append(dict(opt=opt,timing_source_opt=source_opt,check=i,name=c['name'],chapter=c['chapter'],decode_format_seconds=b-a,chapter_load_seconds=ready-start,chapter_sha256=hashlib.sha256(data).hexdigest()))
for i in range(12):
 for group in [1,2,3,4]:assert rows[i]['chapter_sha256']==rows[12*group+i]['chapter_sha256']
summary=[]
for sample in ['Genesis1','Psalm119','John3','Psalm117']:
 r=dict(sample=sample)
 for opt in ['Os','O1','O2','O3','Oz']:
  chosen=[x for x in rows if x['opt']==opt and x['name'].split('-')[0]==sample];assert len(chosen)==3
  r[opt]={metric:dict(median=statistics.median(x[metric] for x in chosen),min=min(x[metric] for x in chosen),max=max(x[metric] for x in chosen)) for metric in ['decode_format_seconds','chapter_load_seconds']}
 summary.append(r)
source_hashes={}
for opt in ['Os','O1','O2','O3']:
 for item in load(B/('neo-'+opt)/'manifest.json'):
  if Path(item['path']).name in ['BibleWise.c','Decoder.c','Search.c','Formatting.c','Makefile','BibleWiseHarness.lua','BibleWiseProbe.h','neodiag']:
   source_hashes[Path(item['path']).name]=item['sha256']
result=dict(source_sha256=source_hashes,compiler_version=subprocess.check_output(['m68k-linux-gnu-gcc','--version'],text=True).splitlines()[0],date='2026-11-30',release_and_test_rom=load(B/'rom-results.json'),samples=summary,timing_cases=rows,byte_identical_chapters=True,native_checkpoints=52,reused_timing_aliases={"Oz":"Os (byte-identical release and test packages)"},font='Book Small (13 px)',
 notes='Release ROM sizes; actual applet timing using existing test probes, production fonts/editor/formatter/SDK/PIC and Full index; only Decoder.o differs within each pair.')
import sys;sys.path.insert(0,str(P.parent))
from compact_results import publish
publish(P,result)
for r in summary:
 print(r['sample'],*(f"{r[o][m]['median']*1000:.3f}" for m in ['decode_format_seconds','chapter_load_seconds'] for o in ['Os','O1','O2','O3','Oz']))

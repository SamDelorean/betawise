#!/usr/bin/env python3
"""Pinned, checksum-verified corpus import; preserve every raw event/session."""
import argparse,csv,hashlib,json,os,urllib.request
from pathlib import Path
p=argparse.ArgumentParser();p.add_argument('--directory',type=Path,required=True);p.add_argument('--task',choices=['1','2','all'],default='all');p.add_argument('--offline',action='store_true');a=p.parse_args();manifest=json.loads(Path(__file__).with_name('kupa-manifest.json').read_text());a.directory.mkdir(parents=True,exist_ok=True)
for task in ['1','2'] if a.task=='all' else [a.task]:
 name=f'KUPA-KEYS-TASK-{task}.csv';info=manifest['files'][name];file=a.directory/name
 if not file.exists():
  if a.offline:raise FileNotFoundError(file)
  url=f"{manifest['repository']}/resolve/{manifest['revision']}/{name}";part=file.with_suffix('.partial')
  with urllib.request.urlopen(url,timeout=60) as response,part.open('wb') as out:
   while chunk:=response.read(1024*1024):out.write(chunk)
  part.replace(file)
 h=hashlib.sha256()
 with file.open('rb') as f:
  while chunk:=f.read(1024*1024):h.update(chunk)
 assert file.stat().st_size==info['bytes'] and h.hexdigest()==info['sha256'],f'Checksum mismatch: {file}'
 sessions={};rows=0
 with file.open(newline='') as f:
  for row,r in enumerate(csv.DictReader(f),2):
   rows+=1;s=sessions.setdefault(r['id'],dict(first_row=row,last_row=row,events=0,key_down=0,captures=0,undo_shortcuts=0,redo_shortcuts=0));s['last_row']=row;s['events']+=1;s['key_down']+=r['type']=='down';s['captures']+=r['type']=='capture'
   if r['type']=='down' and (r['ctrl_key']=='True' or r['meta_key']=='True') and r['key_code'] in ('KeyZ','KeyY'):
    s['redo_shortcuts' if r['key_code']=='KeyY' or r['shift_key']=='True' else 'undo_shortcuts']+=1
 index=dict(repository=manifest['repository'],revision=manifest['revision'],file=name,sha256=info['sha256'],rows=rows,sessions=sessions)
 (a.directory/f'task-{task}-index.json').write_text(json.dumps(index,indent=2)+'\n');print('Indexed',name,len(sessions),'sessions',rows,'events',flush=True)

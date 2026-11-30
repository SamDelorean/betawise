#!/usr/bin/python3
"""Mousepad's GtkSourceView 4 engine; public buffer/undo APIs, no GUI."""
import gi,json,sys,traceback
gi.require_version('GtkSource','4')
from gi.repository import GtkSource

def run(spec):
 b=GtkSource.Buffer();b.set_max_undo_levels(1000);text='';caret=0;history=[];current=0;steps=[dict(kind=0,pos=0,n=0,payload='',text='',caret=0)]
 def actual():return b.get_text(b.get_start_iter(),b.get_end_iter(),True)
 def record(kind,pos=0,n=0,payload=''):
  assert actual()==text,(kind,repr(actual()),repr(text))
  steps.append(dict(kind=kind,pos=pos,n=n,payload=payload,text=actual(),caret=caret))
 def transaction(pos,n,payload):
  b.begin_user_action()
  if n:b.delete(b.get_iter_at_offset(pos),b.get_iter_at_offset(pos+n))
  if payload:b.insert(b.get_iter_at_offset(pos),payload)
  # GtkSourceView 4 otherwise merges adjacent one-subaction groups. This
  # reversible pair makes the explicit user action nonmergeable. The marker
  # never appears in any expected buffer or in AlphaWord input.
  end=b.get_char_count();b.insert(b.get_end_iter(),'~');b.delete(b.get_iter_at_offset(end),b.get_end_iter());b.end_user_action()
 def edit(a):
  nonlocal text,caret,history,current
  pos=0 if not text else 0 if a['pos']%5==0 else len(text) if a['pos']%5==1 else len(text)-1 if a['pos']%5==2 else a['pos']%(len(text)+1)
  kind=1 if a['kind']==1 or not text else 2 if a['kind']==2 else 5;n=0 if kind==1 else min(a['n'],len(text)-pos or len(text))
  if kind!=1 and pos+n>len(text):pos=len(text)-n
  payload='' if kind==2 else a['text']
  # Neo selects backwards with Shift+Left for replacement: caret=start,
  # anchor=end. Deletion uses Backspace from the range's right edge.
  caret=pos if kind==5 else pos+n;before=(text,caret)
  transaction(pos,n,payload);text=text[:pos]+payload+text[pos+n:];caret=pos+len(payload)
  history=history[:current]+[(before,(text,caret))];current+=1;record(kind,pos,n,payload)
 def undo():
  nonlocal text,caret,current
  if not current:return
  assert b.can_undo();b.undo();current-=1;text,caret=history[current][0];record(3)
 def redo():
  nonlocal text,caret,current
  if current<len(history):assert b.can_redo();b.redo();text,caret=history[current][1];current+=1
  else:assert not b.can_redo()
  record(4)
 edits=spec if isinstance(spec,list) else spec['edits'];walk=[] if isinstance(spec,list) else spec['walk']
 for a in edits:edit(a)
 final=text
 for _ in edits:undo()
 assert text==''
 for _ in edits:redo()
 assert text==final
 undo();pos=len(text);edit(dict(kind=1,pos=1,n=0,text='x')) if pos else edit(dict(kind=1,pos=0,n=0,text='x'));redo()
 for a in walk:
  if a['kind']==0:undo()
  elif a['kind']==4:redo()
  else:edit(a)
 return dict(steps=steps,edits=len(edits))
if __name__=='__main__':
 for line in sys.stdin:
  try:print(json.dumps(dict(ok=True,**run(json.loads(line)))),flush=True)
  except Exception:print(json.dumps(dict(ok=False,error=traceback.format_exc())),flush=True)

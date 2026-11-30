#!/usr/bin/env python3
"""Exact standalone decode, original root sequence and Full-index API checks."""
import ctypes,json,struct,hashlib,concurrent.futures
from pathlib import Path
import prepare as p
from format_data import read_formatting,inline_formatting
HERE=Path(__file__).resolve().parent;BUILD=HERE/'build'
sha=lambda b:hashlib.sha256(b).hexdigest()
class Decoder:
 def __init__(self,codec):
  self.lib=ctypes.CDLL(str(BUILD/codec/'host.so'));self.fn=self.lib.decode_chapter
  self.fn.argtypes=[ctypes.c_void_p,ctypes.c_uint32,ctypes.c_uint,ctypes.c_void_p,ctypes.c_uint,ctypes.POINTER(ctypes.c_uint)];self.fn.restype=ctypes.c_uint
 def decode(self,image,ch):
  buf=ctypes.create_string_buffer(image);out=ctypes.create_string_buffer(65536);err=ctypes.c_uint()
  n=self.fn(buf,len(image),ch,out,65536,ctypes.byref(err));assert err.value==0,(ch,err.value);return out.raw[:n]
 def search(self,image,index,query,mode):
  fn=self.lib.search_probe;fn.argtypes=[ctypes.c_void_p,ctypes.c_uint,ctypes.c_void_p,ctypes.c_uint,ctypes.c_char_p,ctypes.c_uint,ctypes.POINTER(ctypes.c_uint16)];fn.restype=ctypes.c_int
  a=ctypes.create_string_buffer(image);b=ctypes.create_string_buffer(index);out=(ctypes.c_uint16*5)();status=fn(a,len(image),b,len(index),query.encode(),mode,out);assert status in [-1,1],(query,status);return [status]+list(out) if status==1 else [status]

if __name__=='__main__':
 raw,tokens=inline_formatting(read_formatting('kjv',p.APP/'upstream'));folder=BUILD/'expected';folder.mkdir(exist_ok=True)
 for i,b in enumerate(raw):(folder/(str(i)+'.bin')).write_bytes(b)
 hashes=[sha(b) for b in raw];(BUILD/'expected-hashes.json').write_text(json.dumps(hashes,indent=2)+'\n')
 index=(BUILD/'data/search.bin').read_bytes();queries=[('God',0),('Melchizedek',0),('xyzzy',0),('in the beginning',1),('so loved',1),('hypocrit*',0),('love* world',2)]
 baseline=Decoder('huffman');huf=(BUILD/'huffman.bin').read_bytes();expected_queries={q+'|'+str(mode):baseline.search(huf,index,q,mode) for q,mode in queries}
 def check(name):
  image=(BUILD/(name+'.bin')).read_bytes();decoder=Decoder('huffman' if name=='huffman' else 'rans')
  for ch in range(1188,-1,-1):assert decoder.decode(image,ch)==raw[ch],(name,ch)
  # CDF root symbols can include zero-probability dictionary/phrase IDs; decoded
  # native output and search pruning must retain their original meanings.
  actual={q+'|'+str(mode):decoder.search(image,index,q,mode) for q,mode in queries};assert actual==expected_queries,name
  return dict(variant=name,chapters=1189,native_bytes=sum(map(len,raw)),sha256=sha(image),search_checks=len(queries),passed=True)
 with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:results=list(pool.map(check,p.VARIANTS))
 # All sidecars are immutable shared input, not additional differently-trained indices.
 original={n:sha((BUILD/'data'/n).read_bytes()) for n in ['search.bin','pruning.bin','verses.bin']}
 out=dict(cases=results,chapter_checks=sum(c['chapters'] for c in results),index_checks=sum(c['search_checks'] for c in results),
     sidecar_sha256=original,first_search_results=expected_queries,passed=True)
 (BUILD/'verification.json').write_text(json.dumps(out,indent=2)+'\n');print(json.dumps(out,indent=2))

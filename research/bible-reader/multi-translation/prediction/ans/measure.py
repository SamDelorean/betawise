#!/usr/bin/env python3
"""ROM-ready predictive Huffman, compact rANS and hybrid tANS measurements."""
import argparse,array,bisect,ctypes,hashlib,heapq,importlib.util,json,math,pickle,struct,subprocess,sys
from collections import Counter
from pathlib import Path
HERE=Path(__file__).resolve().parent;BUILD=HERE/'build';PRED=HERE.parent
spec=importlib.util.spec_from_file_location('prediction_driver',PRED/'measure.py');old=importlib.util.module_from_spec(spec);spec.loader.exec_module(old)
U16=lambda xs:struct.pack('>'+str(len(xs))+'H',*xs)
sha=lambda b:hashlib.sha256(b).hexdigest()
VARIANTS=['huffman','huffman-fast','rans-cdf','rans-bucket4','rans-bucket8','rans-flat-global','rans-mixed12','rans-huff','rans-adaptive8','rans-huff8','tans5-64','tans7-64','tans9-64','tans7-256','tansp5-64','tansp7-64','tansp9-64','tansp7-256']
class Pool:
 def __init__(self,blob=b''):self.blob=bytearray(blob);self.cache={};self.lookup_bytes=0
 def add(self,b,lookup=False):
  if not b:return 0
  if b in self.cache:return self.cache[b]
  while len(self.blob)%4:self.blob.append(0)
  off=len(self.blob);self.blob.extend(b);self.cache[b]=off
  if lookup:self.lookup_bytes+=len(b)
  return off

def normalize(counts,bits):
 scale=1<<bits;total=sum(counts);assert len(counts)<=scale
 f=[max(1,c*scale//total) for c in counts];diff=scale-sum(f)
 if diff>0:
  heap=[(-c*math.log2((n+1)/n),i) for i,(c,n) in enumerate(zip(counts,f))];heapq.heapify(heap)
  for _ in range(diff):
   _,i=heapq.heappop(heap);f[i]+=1;n=f[i];heapq.heappush(heap,(-counts[i]*math.log2((n+1)/n),i))
 elif diff<0:
  heap=[(c*math.log2(n/(n-1)),i) for i,(c,n) in enumerate(zip(counts,f)) if n>1];heapq.heapify(heap)
  for _ in range(-diff):
   _,i=heapq.heappop(heap);f[i]-=1;n=f[i]
   if n>1:heapq.heappush(heap,(counts[i]*math.log2(n/(n-1)),i))
 assert sum(f)==scale and min(f)>0;return tuple(f)

def tans_table(freq,bits):
 size=1<<bits;step=(size>>1)+(size>>3)+3;pos=0;spread=[None]*size
 for s,n in enumerate(freq):
  for _ in range(n):spread[pos]=s;pos=(pos+step)&(size-1)
 assert pos==0 and None not in spread
 nexts=list(freq);table=[];cumulative=[];total=0
 for n in freq:cumulative.append(total);total+=n
 enc=[0]*size;cursor=cumulative.copy();delta=[]
 for u,s in enumerate(spread):
  ns=nexts[s];nexts[s]+=1;nb=bits-(ns.bit_length()-1);base=(ns<<nb)-size
  table.append((s,base,nb));enc[cursor[s]]=size+u;cursor[s]+=1
 for s,n in enumerate(freq):
  maxbits=bits-((n-1).bit_length()-1) if n>1 else bits
  delta.append(((maxbits<<16)-(n<<maxbits),cumulative[s]-n))
 # Verify every transition, including symbols with skewed probabilities.
 for s in range(len(freq)):
  dn,df=delta[s]
  for state in range(size,2*size):
   nb=(state+dn)>>16;idx=enc[(state>>nb)+df]-size;ds,base,dbits=table[idx]
   assert ds==s and nb==dbits and base+(state&((1<<nb)-1))==state-size
 return b''.join(struct.pack('>HHBB',s,base,nb,0) for s,base,nb in table),(enc,delta)

def read_tape(path):
 b=path.read_bytes();assert b[:8]==b'BWTAPE01';family,alphabet,nc,nd,nchap=struct.unpack_from('>5I',b,8);pos=28;channels={}
 for _ in range(nc):
  ch,base,n=struct.unpack_from('>III',b,pos);pos+=12;ctx=[]
  for _ in range(n):key,did=struct.unpack_from('>QI',b,pos);pos+=12;ctx.append((key,did))
  channels[ch]=(base,ctx)
 nodes=[]
 for _ in range(nd):
  n=struct.unpack_from('>I',b,pos)[0];pos+=4;values=[];freq=[]
  for _ in range(n):v,f=struct.unpack_from('>HI',b,pos);pos+=6;values.append(v);freq.append(f)
  nodes.append((values,freq))
 tapes=[];visits=Counter()
 for _ in range(nchap):
  n=struct.unpack_from('>I',b,pos)[0];pos+=4;events=[]
  for _ in range(n):did,sym=struct.unpack_from('>IH',b,pos);pos+=6;events.append((did,sym));visits[did]+=1
  tapes.append(events)
 assert pos==len(b);return dict(family=family,alphabet=alphabet,channels=channels,nodes=nodes,tapes=tapes,visits=visits)

def huffman(freq):
 if len(freq)==1:return [(0,0)]
 lengths=old.m.huffman_lengths(dict(enumerate(freq)));codes=old.m.canonical_codes([lengths[i] for i in range(len(freq))]);return [codes[i] for i in range(len(freq))]

def build_model(tape,variant):
 family=tape['family'];nodes=tape['nodes'];bases={v[0] for v in tape['channels'].values()};codec=1 if variant.startswith('huffman') else 3 if variant.startswith('tans') else 4 if variant.startswith('rans-huff') else 2
 qbits=int(variant.split('-')[0][5 if variant.startswith('tansp') else 4:]) if codec==3 else 0;lowerexp=16 if variant in ['rans-adaptive8','rans-huff8'] else 20 if variant=='rans-mixed12' else 23
 shape_nodes={};tans_data={};selected=set();table_budget=int(variant.split('-')[1])*1024 if codec==3 else 0
 if codec==3:
  counts=Counter()
  for did,(values,freq) in enumerate(nodes):
   if 1<len(freq)<=1<<qbits:
    shape=normalize(freq,qbits);shape_nodes[did]=shape;counts[shape]+=tape['visits'][did]
  used=0
  for shape,n in sorted(counts.items(),key=lambda item:(-item[1]/(4 if variant.startswith('tansp') and len(item[0])<=256 else 6),item[0])):
   size=(4 if variant.startswith('tansp') and len(shape)<=256 else 6)*(1<<qbits)
   if used+size<=table_budget:selected.add(shape);used+=size
 header=bytearray(64+7*12);channel_off=64;positions={}
 for ch in range(7):
  if ch not in tape['channels']:continue
  base,ctx=tape['channels'][ch];positions[base]=len(header);header.extend(b'\0'*16)
  ctxoff=len(header)
  for key,did in ctx:header.extend(struct.pack('>Q',key));positions[did]=len(header);header.extend(b'\0'*16)
  struct.pack_into('>III',header,64+12*ch,positions[base],ctxoff,len(ctx))
 pool=Pool(header);coding=[];kind_counts=Counter();normalized={};shape_cache={}
 for did,(values,weights) in enumerate(nodes):
  n=len(values);dataoff=auxoff=0;bits=0;kind=0;outvalues=values;info={}
  if n==1:pass
  elif codec==1 or (codec==4 and did in bases and n>=64):
   kind=1;codes=huffman(weights);order=sorted(range(n),key=lambda i:(codes[i][1],i));outvalues=[values[i] for i in order];maximum=max(l for c,l in codes)
   groups=bytearray(struct.pack('>HH',maximum,0))
   for length in range(maximum+1):
    group=[i for i in order if codes[i][1]==length];groups.extend(struct.pack('>IHH',codes[group[0]][0] if group else 0,order.index(group[0]) if group else 0,len(group)))
   dataoff=pool.add(bytes(groups));bits=8 if did in bases and n>=32 else 4 if variant=='huffman-fast' and n>=4 else 0
   if bits:
    lookup=[0]*(1<<bits);ordered={s:i for i,s in enumerate(order)}
    for s,(code,length) in enumerate(codes):
     if length<=bits:
      for prefix in range(code<<(bits-length),(code+1)<<(bits-length)):lookup[prefix]=(ordered[s]<<6)|length
    auxoff=pool.add(struct.pack('>'+str(len(lookup))+'I',*lookup),True)
   info['codes']=codes
  elif codec==3 and did in shape_nodes and shape_nodes[did] in selected:
   kind=5;bits=qbits;shape=shape_nodes[did]
   if shape not in shape_cache:shape_cache[shape]=tans_table(shape,qbits)
   table,encoding=shape_cache[shape]
   if variant.startswith('tansp') and n<=256:
    kind=6;table=b''.join(struct.pack('>HBB',base,sym,nb) for sym,base,nb,pad in struct.iter_unpack('>HHBB',table))
   dataoff=pool.add(table,True);info['tans']=encoding
  else:
   bits=max(8,min(16,(n-1).bit_length()+4)) if variant in ['rans-adaptive8','rans-huff8'] else max(12,min(16,(n-1).bit_length()+2)) if variant=='rans-mixed12' else 16
   freq=normalize(weights,bits);starts=[];ends=[];total=0
   for f in freq:starts.append(total);total+=f;ends.append(total)
   kind=2;dataoff=pool.add(U16([v&65535 for v in ends]));info.update(freq=freq,starts=starts)
   bucketbits=4 if variant in ['rans-bucket4','rans-flat-global'] or codec in [3,4] else 8 if variant=='rans-bucket8' else 0
   if variant=='rans-flat-global' and did in bases and n>=128:
    slots=[]
    for i,f in enumerate(freq):slots.extend([i]*f)
    kind=4;auxoff=pool.add(U16(slots),True)
   elif bucketbits and n>=8:
    kind=3;bins=1<<bucketbits;lookup=[min(n-1,bisect.bisect_right(ends,i<<(bits-bucketbits))) for i in range(bins+1)]
    auxoff=pool.add(bytes([bucketbits,0,0,0])+U16(lookup),True)
  valoff=pool.add(U16(outvalues));struct.pack_into('>HBBIII',pool.blob,positions[did],n,kind,bits,valoff,dataoff,auxoff)
  info.update(kind=kind,bits=bits);coding.append(info);kind_counts[kind]+=1
 struct.pack_into('>8s9I',pool.blob,0,b'BWENT001',family,tape['alphabet'],codec,qbits,len(nodes),channel_off,lowerexp,len(pool.blob),0)
 return bytes(pool.blob),coding,dict(codec=codec,lowerexp=lowerexp,qbits=qbits,lookup_bytes=pool.lookup_bytes,kind_counts=dict(kind_counts),tans_shapes=len(shape_cache))

class BitWriter:
 def __init__(self):self.buf=0;self.n=0;self.out=bytearray()
 def put(self,v,n):
  self.buf=(self.buf<<n)|v;self.n+=n
  while self.n>=8:self.n-=8;self.out.append((self.buf>>self.n)&255)
  self.buf&=(1<<self.n)-1
 def finish(self):
  if self.n:self.out.append(self.buf<<(8-self.n))
  return bytes(self.out)

def encode(events,coding,meta):
 codec=meta['codec'];lower=1<<meta['lowerexp']
 if codec==1:
  out=BitWriter()
  for did,sym in events:
   if coding[did]['kind']:code,n=coding[did]['codes'][sym];out.put(code,n)
  return out.finish()
 state=lower;back=[];tstate=1<<meta['qbits'];chunks=[]
 for did,sym in reversed(events):
  c=coding[did]
  if c['kind'] in [0,1]:continue
  if c['kind'] in [5,6]:
   enc,delta=c['tans'];dn,df=delta[sym];nb=(tstate+dn)>>16;chunks.append((tstate&((1<<nb)-1),nb));tstate=enc[(tstate>>nb)+df]
  else:
   bits=c['bits'];freq=c['freq'][sym];start=c['starts'][sym];threshold=((lower>>bits)<<8)*freq
   while state>=threshold:back.append(state&255);state>>=8
   state=((state//freq)<<bits)+(state%freq)+start
 raw=bytes(reversed(back))
 if codec==2:return struct.pack('>I',state)+raw
 if codec==4:
  out=BitWriter()
  for did,sym in events:
   if coding[did]['kind']==1:code,n=coding[did]['codes'][sym];out.put(code,n)
  return struct.pack('>II',state,len(raw))+raw+out.finish()
 out=BitWriter()
 for v,n in reversed(chunks):out.put(v,n)
 return struct.pack('>III',state,tstate-(1<<meta['qbits']),len(raw))+raw+out.finish()

def compile_all():
 BUILD.mkdir(exist_ok=True,parents=True)
 src=(PRED/'codec.cpp').read_text();src=src[:src.index('int main(int argc,char** argv)')];src=src.replace('#include "../../context_codec.cpp"','#include "'+str((PRED/'../../context_codec.cpp').resolve())+'"');(BUILD/'predictor.hpp').write_text(src)
 subprocess.run(['g++','-O2','-std=c++17',str(HERE/'dump.cpp'),'-o',str(BUILD/'dump')],check=True)
 subprocess.run(['gcc','-O2','-shared','-fPIC',str(HERE/'native.c'),'-o',str(BUILD/'native.so')],check=True)
 flags=['-m68000','-msoft-float','-O2','-ffreestanding','-fno-builtin','-fomit-frame-pointer','-fno-store-merging','-ffunction-sections','-fdata-sections','-fstack-usage','-DNATIVE_BENCH']
 subprocess.run(['m68k-linux-gnu-gcc',*flags,'-c',str(HERE/'native.c'),'-o',str(BUILD/'bench.o')],check=True)
 (BUILD/'link.ld').write_text('SECTIONS { . = 0x40000; .text : { *(.text*) *(.rodata*) } .data : { *(.data*) } . = 0x58000; .bss : { *(.bss*) *(COMMON) } _end = .; }')
 subprocess.run(['m68k-linux-gnu-ld','--gc-sections','-e','benchmark','-T',str(BUILD/'link.ld'),str(BUILD/'bench.o'),'-o',str(BUILD/'bench.elf')],check=True)
 subprocess.run(['m68k-linux-gnu-objcopy','-O','binary',str(BUILD/'bench.elf'),str(BUILD/'bench.bin')],check=True)
 symbols={s.split()[2]:int(s.split()[0],16) for s in subprocess.check_output(['m68k-linux-gnu-nm',str(BUILD/'bench.elf')],text=True).splitlines() if len(s.split())==3}
 (BUILD/'symbols.json').write_text(json.dumps(symbols,indent=2)+'\n')
 (BUILD/'build-provenance.json').write_text(json.dumps(dict(flags=flags,native_c_sha256=sha((HERE/'native.c').read_bytes()),prediction_cpp_sha256=sha((PRED/'codec.cpp').read_bytes()),source_sha256=sha((HERE/'dump.cpp').read_bytes())),indent=2)+'\n')
 print(subprocess.check_output(['m68k-linux-gnu-size',str(BUILD/'bench.elf')],text=True),flush=True)

class HostDecoder:
 def __init__(self):
  self.lib=ctypes.CDLL(str(BUILD/'native.so'));self.fn=self.lib.prediction_decode
  self.fn.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.c_uint,ctypes.c_void_p,ctypes.c_uint,ctypes.POINTER(ctypes.c_uint)];self.fn.restype=ctypes.c_uint
 def decode(self,blob,descriptor,mode):
  buf=ctypes.create_string_buffer(bytes(blob));out=ctypes.create_string_buffer(65536);error=ctypes.c_uint()
  n=self.fn(ctypes.addressof(buf),ctypes.addressof(buf)+descriptor,mode,ctypes.addressof(out),65536,ctypes.byref(error))
  assert error.value==0,('native error',error.value,mode)
  return out.raw[:n]

def base_data(base,view,union):
 loader=old.full if view=='full' else old.body;d=loader(base)
 image=(old.PARENT/'build'/(base+'-container.bin') if view=='full' else old.BUILD/(base+'-body-container.bin')).read_bytes()
 ms,nw,ds,hs,nc,_,nr,_=struct.unpack_from('>8I',image,8);start=64+ms+ds;model=image[start:start+hs];grammar=image[start+hs:start+hs+4*nr];ix=start+hs+4*nr;payload=ix+16*nc
 records=[struct.unpack_from('>IIIHH',image,ix+16*i) for i in range(nc)]
 mapper={w:i for i,w in enumerate(union)};fixed=U16([mapper[w] for w in d['words']]);extra=len(fixed)-len(old.m.mapping_bytes(d['words'],union)[0])
 return dict(data=d,model=model,grammar=grammar,streams=[image[payload+r[0]:payload+r[0]+r[1]] for r in records],records=records,terminals=nw,map=fixed,map_extra=extra)

def make_desc(pool,model,payload,source,expected,actions,dictionary,alphabet,base,ch):
 vals=[pool.add(model),pool.add(payload),len(payload),pool.add(U16(source)),len(source),len(expected),actions,pool.add(dictionary),alphabet,
       pool.add(base['model']),pool.add(base['grammar']),pool.add(base['streams'][ch]),len(base['streams'][ch]),base['records'][ch][2],base['terminals'],pool.add(base['map'])]
 return pool.add(struct.pack('>16I',*vals))

def run(pair,view,variants):
 folder=BUILD/(pair+'-'+view);folder.mkdir(exist_ok=True)
 r=json.loads((PRED/'build'/(pair+'-'+view)/'results.json').read_text());b=min((v for v in r['candidates'].values() if v['family'] in ['aligned-source','aligned-mixed','edit-mixed']),key=lambda v:v['total_bytes'])
 name=next(k for k,v in r['candidates'].items() if v is b);prior=PRED/'build'/(pair+'-'+view);tape_path=folder/'events.bin'
 if not tape_path.exists():subprocess.run([str(BUILD/'dump'),str(prior/(name+'.bin')),str(prior/('edit-input.bin' if b['family']=='edit-mixed' else 'aligned-input.bin')),str(tape_path)],check=True)
 tape=read_tape(tape_path);source=old.read_sequences((prior/'source.bin').read_bytes()[4:]);expected=old.read_sequences((prior/'expected.bin').read_bytes())
 base_name,target=pair.split('-');loader=old.full if view=='full' else old.body;a,td=loader(base_name),loader(target);union=sorted(set(a['words'])|set(td['words']));dictionary=(prior/'dictionary.bin').read_bytes();base=base_data(base_name,view,union)
 native=[old.encode_native(''.join(union[i] for i in seq)) for seq in expected];assert [sha(raw) for raw in native]==td['chapter_hashes']
 oldarchive=(prior/(name+'.bin')).read_bytes();ms=struct.unpack_from('>I',oldarchive,24)[0];oldrecords=[struct.unpack_from('>4I2H',oldarchive,64+ms+20*i) for i in range(len(source))]
 results=json.loads((folder/'results.json').read_text()) if (folder/'results.json').exists() else {}
 host=HostDecoder()
 for variant in variants:
  print(pair,view,variant,flush=True);model,coding,meta=build_model(tape,variant);packed=[encode(events,coding,meta) for events in tape['tapes']]
  ix=bytearray();payload=bytearray()
  for i,p in enumerate(packed):
   ix.extend(struct.pack('>4I2H',len(payload),len(p),oldrecords[i][2],len(expected[i]),oldrecords[i][4],oldrecords[i][5]));payload.extend(p)
  archive=struct.pack('>8s4I',b'BWANS001',tape['family'],len(union),len(source),len(model)).ljust(64,b'\0')+model+ix+payload
  (folder/(variant+'.bin')).write_bytes(archive);(folder/(variant+'-model.bin')).write_bytes(model)
  # C decoder is independent of the Python encoder, with actual causal contexts.
  for i in range(len(source)-1,-1,-1):
   pool=Pool();desc=make_desc(pool,model,packed[i],source[i],expected[i],oldrecords[i][2],dictionary,len(union),base,i)
   assert host.decode(pool.blob,desc,0)==native[i],(variant,i,'conditional')
   assert host.decode(pool.blob,desc,1)==native[i],(variant,i,'combined')
  cost=r['retained_bytes']+base['map_extra']+len(archive)
  results[variant]=dict(total_bytes=cost,archive_bytes=len(archive),model_bytes=len(model),payload_bytes=len(payload),lookup_bytes=meta['lookup_bytes'],
    source_map_extra_bytes=base['map_extra'],verified_chapters=len(source),family=b['family'],artifact_sha256=sha(archive),model_sha256=sha(model),**{k:v for k,v in meta.items() if k!='lookup_bytes'})
  (folder/'results.json').write_text(json.dumps(results,indent=2)+'\n')
 print('Complete',pair,view,flush=True)

def main():
 ap=argparse.ArgumentParser();ap.add_argument('--compile',action='store_true');ap.add_argument('--pair',choices=['KJV-NKJV','ESV-NASB']);ap.add_argument('--view',choices=['full','body'],default='full');ap.add_argument('--variant',nargs='+',choices=VARIANTS,default=VARIANTS)
 args=ap.parse_args();BUILD.mkdir(exist_ok=True,parents=True)
 if args.compile:compile_all()
 if args.pair:run(args.pair,args.view,args.variant)
if __name__=='__main__':main()

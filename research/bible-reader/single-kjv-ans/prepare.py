#!/usr/bin/env python3
"""Fresh current KJV build, exact root streams, production and entropy-only codecs."""
import argparse,bisect,ctypes,hashlib,heapq,importlib.util,json,math,os,shutil,struct,subprocess,sys
from collections import Counter
from pathlib import Path
HERE=Path(__file__).resolve().parent;BUILD=HERE/'build';ROOT=HERE.parents[2];APP=ROOT/'applets/BibleWise'
sys.path.insert(0,str(APP))
from compress_text import unpack_symbols
sha=lambda b:hashlib.sha256(b).hexdigest()
VARIANTS=['huffman']+[f'rans{bits}-{lookup}' for bits in [14,15,16] for lookup in ['cdf','bucket4','bucket8','flat']]+[f'rans{bits}-block{block}' for bits in [16,18,20] for block in [16,32]]
READ=r'''static uint16_t RansRead16(const uint8_t* p) {
#ifdef __m68k__
    return *(const uint16_t*)p;
#else
    return ReadBigEndian16(p);
#endif
}
static uint32_t RansRead32(const uint8_t* p) {
#ifdef __m68k__
    return *(const uint32_t*)p;
#else
    return ReadBigEndian32(p);
#endif
}
static uint32_t RansMultiply(uint16_t a, uint16_t b) {
#ifdef __m68k__
    uint32_t value=a;
    __asm__("mulu.w %1,%0":"+d"(value):"d"(b));
    return value;
#else
    return (uint32_t)a*b;
#endif
}
static int ReadHuffmanSymbol(BibleDecoder_t* decoder) {
    uint32_t state=decoder->bit_buffer,slot,high,start,stop,frequency;
    unsigned first=0,last=decoder->entropy_symbol_count,symbol;
    unsigned bits=decoder->max_code_bits;
    if(bits==16){slot=(uint16_t)state;high=state>>16;}
    else {slot=state&decoder->rans_mask;if(bits==18)high=state>>18;else if(bits==20)high=state>>20;else high=state>>bits;}
    if(decoder->padding_bytes==3) {
        unsigned block_bits=decoder->buffered_bits;
        unsigned blocks=(last+(1u<<block_bits)-1)>>block_bits;
        first=0;last=blocks;
        while(first<last){unsigned mid=(first+last)>>1;
            if(RansRead32(decoder->huffman_lookup+4*mid)<=slot)first=mid+1;else last=mid;
        }
        if(!first){FailDecoder(decoder);return -2;}
        --first;start=RansRead32(decoder->huffman_lookup+4*first);symbol=first<<block_bits;
        while(symbol<decoder->entropy_symbol_count){frequency=RansRead16(decoder->huffman_symbols+2*symbol);if(slot<start+frequency)break;start+=frequency;++symbol;}
        if(symbol>=decoder->entropy_symbol_count){FailDecoder(decoder);return -2;}
        stop=start+frequency;
    } else if(decoder->padding_bytes==2) symbol=RansRead16(decoder->huffman_lookup+2*slot);
    else {
        if(decoder->padding_bytes==1) {
            unsigned bucket=slot>>(bits-decoder->buffered_bits);
            first=RansRead16(decoder->huffman_lookup+2*bucket);
            last=RansRead16(decoder->huffman_lookup+2*(bucket+1))+1;
            if(last>decoder->entropy_symbol_count)last=decoder->entropy_symbol_count;
        }
        while(first<last){unsigned mid=(first+last)>>1;
            if(RansRead16(decoder->huffman_symbols+2*mid)<=slot)first=mid+1;
            else last=mid;
        }
        if(!first){FailDecoder(decoder);return -2;}
        symbol=first-1;
    }
    if(symbol>=decoder->entropy_symbol_count){FailDecoder(decoder);return -2;}
    if(decoder->padding_bytes!=3){start=RansRead16(decoder->huffman_symbols+2*symbol);
    stop=symbol+1<decoder->entropy_symbol_count ? RansRead16(decoder->huffman_symbols+2*(symbol+1)):decoder->rans_mask+1;}
    if(stop<=start||slot<start||slot>=stop){FailDecoder(decoder);return -2;}
    frequency=stop-start;
    if(frequency!=65536u)state=RansMultiply((uint16_t)frequency,(uint16_t)high)+slot-start;
    while(state<decoder->rans_lower){if(decoder->input_cursor>=decoder->input_end){FailDecoder(decoder);return -2;}state=(state<<8)|*decoder->input_cursor++;}
    decoder->bit_buffer=state;
    return symbol;
}
'''

def sources():
 for kind in ['huffman','rans']:
  out=BUILD/kind;out.mkdir(parents=True,exist_ok=True)
  for name in ['Decoder.h','Decoder.c','BibleFormat.h','Search.h','Search.c']:shutil.copyfile(APP/name,out/name)
  shutil.copyfile(HERE/'bench.c',out/'bench.c');shutil.copyfile(HERE/'search_probe.c',out/'search_probe.c')
 out=BUILD/'rans';p=out/'Decoder.h';s=p.read_text().replace('uint16_t error;', 'uint16_t entropy_symbol_count;\n    uint32_t rans_lower;\n    uint32_t rans_mask;\n    uint16_t error;');p.write_text(s)
 p=out/'Decoder.c';s=p.read_text().replace('memcmp(image, BIBLE_CONTAINER_MAGIC, 8)','memcmp(image, "KJVRAN04", 8)')
 a=s.index('    if(ReadBigEndian16(decoder->huffman_model)');b=s.index('    decoder->grammar_rules =',a)
 s=s[:a]+'''    decoder->entropy_symbol_count=ReadBigEndian16(decoder->huffman_model+2);
    decoder->rans_mask=(1u<<decoder->max_code_bits)-1;
    decoder->rans_lower=1u<<(decoder->max_code_bits>16?23:decoder->max_code_bits+7);
    if(decoder->max_code_bits<8||decoder->max_code_bits>20||
       ReadBigEndian16(decoder->huffman_model)!=decoder->max_code_bits||
       !decoder->entropy_symbol_count||decoder->entropy_symbol_count>decoder->symbol_count||
       ReadBigEndian16(decoder->huffman_model+4)>3||
       ReadBigEndian16(decoder->huffman_model+6)>decoder->max_code_bits) return FailDecoder(decoder);
    decoder->huffman_symbols=decoder->huffman_model+16;
    decoder->huffman_lookup=decoder->huffman_model+((16+2u*decoder->entropy_symbol_count+3)&~3u);
    if(model_size!=(uint32_t)(decoder->huffman_lookup-decoder->huffman_model)+
       (ReadBigEndian32(decoder->huffman_model+8)<<(ReadBigEndian16(decoder->huffman_model+4)==3?2:1))) return FailDecoder(decoder);
'''+s[b:]
 needle='    decoder->pending_symbol_count = decoder->word_cursor = decoder->word_length = 0;'
 s=s.replace(needle,'''    if(encoded_size<4)return FailDecoder(decoder);
    decoder->bit_buffer=ReadBigEndian32(decoder->input_cursor);
    decoder->input_cursor+=4;
    decoder->buffered_bits=ReadBigEndian16(decoder->huffman_model+6);
    decoder->padding_bytes=ReadBigEndian16(decoder->huffman_model+4);
'''+needle)
 a=s.index('static void RefillBits(');b=s.index('static int ReadWordSpelling(',a);s=s[:a]+READ+'\n'+s[b:]
 s=s.replace('    if(!decoder->remaining_symbols) {\n        return -1;', '''    if(!decoder->remaining_symbols) {
        if(decoder->bit_buffer!=decoder->rans_lower||decoder->input_cursor!=decoder->input_end){FailDecoder(decoder);return -2;}
        return -1;''')
 p.write_text(s)

# Integer frequency normalization with zero probabilities allowed for unused IDs.
def normalize(counts,bits):
 active=[i for i,c in enumerate(counts) if c];weights=[counts[i] for i in active];scale=1<<bits;assert len(active)<=scale
 total=sum(weights);freq=[max(1,c*scale//total) for c in weights];difference=scale-sum(freq)
 if difference>0:
  heap=[(-c*math.log2((f+1)/f),i) for i,(c,f) in enumerate(zip(weights,freq))];heapq.heapify(heap)
  for _ in range(difference):
   _,i=heapq.heappop(heap);freq[i]+=1;f=freq[i];heapq.heappush(heap,(-weights[i]*math.log2((f+1)/f),i))
 elif difference<0:
  heap=[(c*math.log2(f/(f-1)),i) for i,(c,f) in enumerate(zip(weights,freq)) if f>1];heapq.heapify(heap)
  for _ in range(-difference):
   _,i=heapq.heappop(heap);freq[i]-=1;f=freq[i]
   if f>1:heapq.heappush(heap,(weights[i]*math.log2(f/(f-1)),i))
 result=[0]*len(counts)
 for i,f in zip(active,freq):result[i]=f
 assert sum(result)==scale;return result

def encode(seq,freq,starts,bits):
 lower=1<<(min(bits+7,23));state=lower;back=[]
 for s in reversed(seq):
  f=freq[s];assert f
  limit=((lower>>bits)<<8)*f
  while state>=limit:back.append(state&255);state>>=8
  state=((state//f)<<bits)+(state%f)+starts[s]
  assert lower<=state<lower*256
 return struct.pack('>I',state)+bytes(reversed(back))

def data():
 image=(BUILD/'data/container.bin').read_bytes();ms,nw,ds,hs,nc,_,nr,maximum=struct.unpack_from('>8I',image,8)
 dictionary=image[64+ms:64+ms+ds];model=image[64+ms+ds:64+ms+ds+hs];grammar_start=64+ms+ds+hs
 grammar=image[grammar_start:grammar_start+4*nr];index=grammar_start+4*nr;payload=index+16*nc;cacheoff=struct.unpack_from('>I',image,40)[0]
 order=struct.unpack_from('>'+str(nw+nr)+'H',model,4+8*maximum);codes={}
 for length in range(1,maximum+1):
  first,start,count=struct.unpack_from('>IHH',model,4+8*(length-1))
  for i in range(count):codes[order[start+i]]=(first+i,length)
 records=[struct.unpack_from('>IIIHH',image,index+16*i) for i in range(nc)]
 sequences=[unpack_symbols(image[payload+r[0]:payload+r[0]+r[1]],codes,r[2]) for r in records]
 counts=Counter(s for seq in sequences for s in seq);weights=[counts[i] for i in range(nw+nr)]
 sidecars=sum((BUILD/'data'/n).stat().st_size for n in ['search.bin','pruning.bin','verses.bin'])
 result={'huffman':dict(container_bytes=len(image),data_bytes=len(image)+sidecars,model_bytes=hs,lookup_bytes=1024,payload_bytes=sum(r[1] for r in records),sha256=sha(image),bits=None)}
 for bits in [14,15,16,18,20]:
  freq=normalize(weights,bits);n=max(i for i,f in enumerate(freq) if f)+1;freq=freq[:n];starts=[];p=0
  for f in freq:starts.append(p);p+=f
  packed=[encode(seq,freq,starts,bits) for seq in sequences]
  for lookup in ((['cdf','bucket4','bucket8','flat'] if bits<=16 else [])+(['block16','block32'] if bits>=16 else [])):
   kind=3 if lookup.startswith('block') else 0 if lookup=='cdf' else 2 if lookup=='flat' else 1;bb=(int(lookup[5:]).bit_length()-1) if kind==3 else 0 if kind!=1 else int(lookup[6:]);aux=[]
   if kind==1:aux=[min(n-1,bisect.bisect_right(starts,i<<(bits-bb))-1) for i in range((1<<bb)+1)]
   if kind==2:
    for i,f in enumerate(freq):aux.extend([i]*f)
   if kind==3:
    assert max(freq)<65536
    aux=[starts[i] for i in range(0,n,1<<bb)]+[1<<bits]
   model=bytearray(struct.pack('>4H2I',bits,n,kind,bb,len(aux),0)+struct.pack('>'+str(n)+'H',*(freq if kind==3 else starts)))
   model.extend(b'\0'*((-len(model))%4));model.extend(struct.pack('>'+str(len(aux))+('I' if kind==3 else 'H'),*aux))
   # Keep grammar/records/model naturally aligned; charge dictionary padding.
   dpad=(-64-ms-len(dictionary))%4;newdict=dictionary+b'\0'*dpad;model.extend(b'\0'*((-len(model))%4))
   # Header length validation counts alignment after the auxiliary table too.
   if len(model)!=(16+2*n+3)//4*4+(4 if kind==3 else 2)*len(aux):
    # An even table length leaves two padding bytes; include one unused entry.
    aux.append(0);struct.pack_into('>I',model,8,len(aux))
   newix=bytearray();newpayload=bytearray()
   for r,raw in zip(records,packed):newix.extend(struct.pack('>IIIHH',len(newpayload),len(raw),r[2],r[3],r[4]));newpayload.extend(raw)
   header=bytearray(image[:64]);header[:8]=b'KJVRAN04';struct.pack_into('>I',header,16,len(newdict));struct.pack_into('>I',header,20,len(model));struct.pack_into('>I',header,36,bits)
   body=image[64:64+ms]+newdict+model+grammar+newix+newpayload;struct.pack_into('>I',header,40,64+len(body));blob=header+body+image[cacheoff:]
   name=f'rans{bits}-{lookup}';(BUILD/(name+'.bin')).write_bytes(blob)
   result[name]=dict(container_bytes=len(blob),data_bytes=len(blob)+sidecars,model_bytes=len(model),lookup_bytes=(4 if kind==3 else 2)*len(aux),payload_bytes=len(newpayload),
     dictionary_padding_bytes=dpad,active_symbols=sum(f>0 for f in freq),cdf_ids=n,sha256=sha(blob),bits=bits,max_frequency=max(freq),root_state_high_bound=((1<<(min(bits+7,23)+8))-1)>>bits)
 (BUILD/'huffman.bin').write_bytes(image)
 (BUILD/'roots.bin').write_bytes(struct.pack('>I',nc)+b''.join(struct.pack('>I',len(s))+struct.pack('>'+str(len(s))+'H',*s) for s in sequences))
 (BUILD/'data-results.json').write_text(json.dumps(dict(variants=result,full_search_bytes=(BUILD/'data/search.bin').stat().st_size,
   pruning_bytes=(BUILD/'data/pruning.bin').stat().st_size,verses_bytes=(BUILD/'data/verses.bin').stat().st_size,
   source_results=json.loads((BUILD/'data/results.json').read_text()),root_symbols=sum(map(len,sequences)),root_alphabet=nw+nr),indent=2)+'\n')
 print('Prepared',len(result),'standalone containers',flush=True)

COMMON=['-m68000','-msoft-float','-fomit-frame-pointer','-fshort-enums','-fno-store-merging','-ffunction-sections','-fdata-sections','-fstack-usage','-U_FORTIFY_SOURCE','-D_FORTIFY_SOURCE=0']
def compile_all():
 sources();prune=(BUILD/'data/pruning.bin').read_bytes();allbuilds={}
 for codec in ['huffman','rans']:
  src=BUILD/codec;(src/'prune.c').write_text('const unsigned char BibleGrammarSummary[]={'+','.join(map(str,prune))+'};\n')
  # Native shared decoder helper, exact production API, and full-index search parity.
  subprocess.run(['gcc','-O2','-shared','-fPIC','-fno-builtin','-Wl,-Bsymbolic',str(src/'Decoder.c'),str(src/'Search.c'),str(src/'bench.c'),str(src/'prune.c'),str(src/'search_probe.c'),'-o',str(src/'host.so')],check=True)
  for opt in ['Os','O2']:
   out=BUILD/(codec+'-'+opt);out.mkdir(exist_ok=True);flags=COMMON+['-'+opt,'-I'+str(src)]
   for name in ['Decoder','Search','bench']:
    more=['-DNATIVE_BENCH','-ffreestanding','-fno-builtin'] if name=='bench' else []
    subprocess.run(['m68k-linux-gnu-gcc',*flags,*more,'-c',str(src/(name+'.c')),'-o',str(out/(name+'.o'))],check=True)
   (out/'link.ld').write_text('SECTIONS { . = 0x40000; .text : { *(.text*) *(.rodata*) } .data : { *(.data*) } . = 0x58000; .bss : { *(.bss*) *(COMMON) } _end = .; }')
   # Retain the complete decoder API, including methods used by Full search.
   force=['-u', 'BibleDecoderGetWord','-u','BibleDecoderExpandRule','-u','BibleDecoderReadNode']
   subprocess.run(['m68k-linux-gnu-ld','--gc-sections',*force,'-e','benchmark','-T',str(out/'link.ld'),str(out/'Decoder.o'),str(out/'bench.o'),'-o',str(out/'bench.elf')],check=True)
   subprocess.run(['m68k-linux-gnu-objcopy','-O','binary',str(out/'bench.elf'),str(out/'bench.bin')],check=True)
   syms={s.split()[2]:int(s.split()[0],16) for s in subprocess.check_output(['m68k-linux-gnu-nm',str(out/'bench.elf')],text=True).splitlines() if len(s.split())==3}
   (out/'symbols.json').write_text(json.dumps(syms,indent=2)+'\n')
   sizes=subprocess.check_output(['m68k-linux-gnu-size',str(out/'Decoder.o'),str(out/'bench.elf')],text=True);(out/'sizes.txt').write_text(sizes)
   objtext=int(sizes.splitlines()[1].split()[0]);benchtext=int(sizes.splitlines()[2].split()[0])
   provenance=dict(flags=flags,production_pic_flag_omitted=True,decoder_sha256=sha((src/'Decoder.c').read_bytes()),header_sha256=sha((src/'Decoder.h').read_bytes()),
     search_object_rom_bytes=int(subprocess.check_output(['m68k-linux-gnu-size',str(out/'Search.o')],text=True).splitlines()[1].split()[0]),
     elf_sha256=sha((out/'bench.elf').read_bytes()),decoder_object_rom_bytes=objtext,decoder_and_harness_rom_bytes=benchtext)
   (out/'build-provenance.json').write_text(json.dumps(provenance,indent=2)+'\n');allbuilds[codec+'-'+opt]=provenance
 (BUILD/'code-results.json').write_text(json.dumps(allbuilds,indent=2)+'\n')
 print('Compiled unchanged Huffman and entropy-only rANS at -Os and -O2',flush=True)

if __name__=='__main__':
 ap=argparse.ArgumentParser();ap.add_argument('--data',action='store_true');ap.add_argument('--compile',action='store_true');args=ap.parse_args();BUILD.mkdir(parents=True,exist_ok=True)
 if args.data:data()
 if args.compile:compile_all()

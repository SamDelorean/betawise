"""Check candidate forwarding byte costs and all CCR states on 68000."""
import json,subprocess,sys,os
from pathlib import Path
from elftools.elf.elffile import ELFFile
ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'tools'))
import post_cleanup,relative_calls as adapter
from elf_reader import Image
OUT=ROOT/'tests/qemu/build/post-cleanup';OUT.mkdir(parents=True,exist_ok=True)
os.environ.update(OS3K_CLEANUP='1',OS3K_POST_CLEANUP='1',OS3K_FOLD='1')
LABEL='__bw_call_0000000000000000_0'
cases=[]
for slot in ['-4(%fp)','4(%sp)','%d2']:
 for dest in ['%a0','%a1']:
  name= ('fp' if 'fp' in slot else 'sp' if 'sp' in slot else 'reg')+'-'+dest[1:]
  results=[];sizes=[]
  for mode in ['original','forwarded']:
   final=' move.l '+slot+','+dest+'\n'
   source='.text\n.globl _start\n_start:\n lea stack+128,%sp\n lea report,%a4\n'
   for ccr in range(32):
    source+=' moveq #11,%d2\n moveq #0,%d0\n move.l %d0,%a0\n move.l %d0,%a1\n move.w #'+str(ccr)+',%ccr\n jsr f\n move.w %sr,%d3\n and.l #31,%d3\n move.l %d3,(%a4)+\n move.l %a0,(%a4)+\n move.l %a1,(%a4)+\n move.l %d2,(%a4)+\n move.l stack+116,(%a4)+\n move.l %sp,(%a4)+\n'
   source+=' moveq #4,%d0\n moveq #1,%d1\n move.l #report,%d2\n move.l #768,%d3\n trap #0\n moveq #1,%d0\n moveq #0,%d1\n trap #0\n.type f,@function\nf:\n link.w %fp,#-8\n'+LABEL+':\n lea (0:w,%pc),%a0\n .reloc .-2,R_68K_PC16,target\n move.l %a0,'+slot+'\n'+final+' unlk %fp\n rts\n.size f,.-f\n.section .target,"a"\ntarget: .long 123\n.data\nstack: .space 128\nreport: .space 768\n.section .note.GNU-stack,"",@progbits\n'
   if mode=='forwarded':
    source=post_cleanup.transform(dict(object=name,sites=[dict(label=LABEL,kind='address',register=slot,target='target')]),source,set())
   asm=OUT/(name+'-'+mode+'.s');obj=asm.with_suffix('.o');elf=asm.with_suffix('.elf');asm.write_text(source)
   script=OUT/'layout.lds';script.write_text('ENTRY(_start)\nSECTIONS { .text 0x10000 : { *(.text) } .target 0x18000 : { *(.target) } .data 0x20000 : { *(.data) } }\n')
   subprocess.run(['m68k-linux-gnu-as','-m68000','-o',str(obj),str(asm)],check=True,capture_output=True)
   subprocess.run(['m68k-linux-gnu-ld','-T',str(script),'-o',str(elf),str(obj)],check=True,capture_output=True)
   with elf.open('rb') as stream:sizes.append(next(s['st_size'] for s in ELFFile(stream).get_section_by_name('.symtab').iter_symbols() if s.name=='f'))
   results.append(subprocess.run(['qemu-m68k','-cpu','m68000',str(elf)],check=True,capture_output=True).stdout)
  assert len(results[0])==768 and results[0]==results[1],name
  expected=4 if '(%' in slot and dest=='%a0' else 2 if dest=='%a0' or '(%' in slot else 0
  assert sizes[0]-sizes[1]==expected,(name,sizes,expected)
  cases.append(dict(case=name,states=32,rom_saved=sizes[0]-sizes[1]))
(OUT/'results.json').write_text(json.dumps(cases,indent=2)+'\n');print('PASS',sum(c['states'] for c in cases),'68000 states; register/SP/CCR/private-stack equality and assembled byte costs')

# Another transformed GOT site used to stop the first memory-fold scan. Late
# folding crosses its metadata, and an adjusted field overflow restores GOT.
for rom in [False,True]:
 for placement in ['near','far']+([] if rom else ['field-overflow']):
  directory=OUT/('rom-' if rom else 'ram-')/placement;directory.mkdir(parents=True,exist_ok=True)
  source='.text\n.globl _start\n_start:\n lea stack+256,%sp\n lea 0x80000000,%a5\n lea report,%a4\n'
  for ccr in range(32):
   source+=f' move.w #{ccr},%ccr\n jsr f\n move.w %sr,%d2\n and.l #31,%d2\n move.l %d0,(%a4)+\n move.l %d1,(%a4)+\n move.l %d2,(%a4)+\n move.l %sp,(%a4)+\n'
  source+=' moveq #4,%d0\n moveq #1,%d1\n move.l #report,%d2\n move.l #512,%d3\n trap #0\n moveq #1,%d0\n moveq #0,%d1\n trap #0\n.type f,@function\nf:\n\tmove.l target@GOT(%a5),%a0\n\tmove.l other@GOT(%a5),%a1\n\tmove.l 14(%a0),%d0\n\tmove.l #0,%a0\n\tmove.l %a1,%d1\n\trts\n.size f,.-f\n.section .target,"a'+('' if rom else 'w')+'"\ntarget: .space 14\n.long 123\nother: .long 456\n.data\nstack: .space 256\nreport: .space 512\n.section .note.GNU-stack,"",@progbits\n'
  address={'near':0x80001000,'far':0x80009000,'field-overflow':0x80007ffc}[placement]
  text='.rom 0x10000 : { *(.text) '+(('. = '+('0x11000' if placement=='far' else '0x1000')+'; *(.target)') if rom else '')+' }'
  data=f'.ram 0x{address:x} : {{ *(.target) *(.data) }}' if not rom else '.ram 0x80001000 : { *(.data) }'
  script=directory/'layout.lds';script.write_text('ENTRY(_start)\nSECTIONS { '+text+' .got 0x80000000 : { *(.got*) } '+data+' }\n')
  record=adapter.make_record(source,directory/'input.o');labels={s['label'] for s in record['sites']};assert len(labels)==2
  assert not record['sites'][0].get('fold')
  outputs=[]
  for mode in ['original','prior','post']:
   os.environ['OS3K_POST_CLEANUP']='1' if mode=='post' else '0'
   disabled=labels.copy() if mode=='original' else set();obj=directory/(mode+'.o');elf=obj.with_suffix('.elf')
   for iteration in range(4):
    compiled=adapter.compile_record(record,obj,disabled,labels if rom else set());assert compiled.returncode==0,compiled.stderr
    linked=subprocess.run([adapter.LD,'-T',str(script),str(obj),'--emit-relocs','--noinhibit-exec','-o',str(elf)],capture_output=True)
    bad=adapter.overflow_sites(elf,labels)-disabled
    if bad:disabled|=bad;continue
    assert linked.returncode==0,linked.stderr;break
   else:raise AssertionError('late fold fallback did not converge')
   outputs.append(subprocess.run(['qemu-m68k','-cpu','m68000',str(elf)],check=True,capture_output=True).stdout)
   if mode=='post':
    folded=any(h['kind']=='memory-fold' for h in post_cleanup.REPORTS[record['object']])
    assert folded==(placement=='near'),(rom,placement,folded,disabled)
    if placement=='field-overflow':assert record['sites'][0]['label'] in disabled
  assert len(outputs[0])==512 and outputs[0]==outputs[1]==outputs[2],(rom,placement)
os.environ['OS3K_POST_CLEANUP']='1'
print('PASS 160 late-fold ROM/RAM states, field-overflow GOT fallback and prior/post equivalence')

# A live SR read must retain the generated helper, while its internal marker
# must never reach GCC's --bitwise-or assembler invocation.
start=source.index('.type f,@function');end=source.index('.size f,.-f')+len('.size f,.-f')
source=source[:start]+'.type f,@function\nf:\n\tmove.l target@GOT(%a5),-(%sp)\n\tmove.w %sr,%d1\n\tmove.l (%sp)+,%d0\n\trts\n.size f,.-f'+source[end:]
source=source.replace(' move.w #',' moveq #0,%d1\n move.w #')
directory=OUT/'live-SR';directory.mkdir(exist_ok=True);script=directory/'layout.lds'
script.write_text('ENTRY(_start)\nSECTIONS { .rom 0x10000 : { *(.text) . = 0x1000; *(.target) } .got 0x80000000 : { *(.got*) } .ram 0x80001000 : { *(.data) } }\n')
record=adapter.make_record(source,directory/'input.o');labels={s['label'] for s in record['sites']};assert len(labels)==1
outputs=[]
for mode in ['original','prior','post']:
 os.environ['OS3K_POST_CLEANUP']='1' if mode=='post' else '0'
 obj=directory/(mode+'.o');elf=obj.with_suffix('.elf')
 compiled=adapter.compile_record(record,obj,labels if mode=='original' else set(),labels);assert compiled.returncode==0,compiled.stderr
 rendered=Path(str(obj)+'.s').read_text();assert post_cleanup.TST_MARK not in rendered
 if mode!='original':assert 'tst.l (%sp)' in rendered
 subprocess.run([adapter.LD,'-T',str(script),str(obj),'-o',str(elf)],check=True,capture_output=True)
 outputs.append(subprocess.run(['qemu-m68k','-cpu','m68000',str(elf)],check=True,capture_output=True).stdout)
assert len(outputs[0])==512 and outputs[0]==outputs[1]==outputs[2]
os.environ['OS3K_POST_CLEANUP']='1'
print('PASS 32 live-SR states; retained TST and assembler provenance stripping in enabled/disabled modes')

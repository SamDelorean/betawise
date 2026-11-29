"""Execute one-hop PC-relative islands, fallback, and local-symbol resolution."""
import os,json,sys,subprocess
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'tools'))
import relative_calls as adapter,pc_islands,object_order
from elf_reader import Image
OUT=ROOT/'tests/qemu/build/pc-islands';OUT.mkdir(parents=True,exist_ok=True)
os.environ.update(OS3K_PC_ISLANDS='1',OS3K_ASM_LIVENESS='0',OS3K_A5_CLEANUP='0')
def errors(kind,error,tb):
 if isinstance(error,subprocess.CalledProcessError):print(error.stderr.decode() if isinstance(error.stderr,bytes) else error.stderr)
 sys.__excepthook__(kind,error,tb)
sys.excepthook=errors
def attempt(records,groups,order,command,output,map_file,work,compile_record,
            overflow_sites,disabled,rom,expected_relocations,fixups):
    # Synthetic Linux executable: retain fixed placement gaps so the CPU can
    # exercise both hops independently of the OS3K header/package integration.
    baseline=Image(output);state=object_order.describe(baseline,map_file,groups,records,order)
    plans,report=pc_islands.plan(baseline,records,state,disabled)
    before=pc_islands.sizes(baseline);report.update(before=before,accepted=False,history=[])
    if not plans:
        report.update(after=before,saved={k:0 for k in before})
        return disabled,rom,report
    saved=output.read_bytes();saved_map=map_file.read_bytes()
    chosen={label for p in plans for label in p['labels']}
    pc_islands.configure(records,plans)
    for record,obj,_ in records:
        compiled=compile_record(record,obj,disabled-chosen,rom|chosen)
        assert compiled.returncode==0,compiled.stderr
    script=work/'islands.lds'
    pc_islands.script_with_islands(Path(command[command.index('-T')+1]),script,plans)
    trial=command.copy();trial[trial.index('-T')+1]=str(script)
    linked=subprocess.run([adapter.LD,*trial,'--noinhibit-exec','--cref','-Map',str(map_file)],capture_output=True)
    image=Image(output);broken=pc_islands.validate(image,plans)
    providers=object_order.resolution_providers(map_file,groups)
    for p in plans:providers.pop(p['name'],None)
    providers.pop('_GLOBAL_OFFSET_TABLE_',None)
    expected={k:v for k,v in state['providers'].items() if k!='_GLOBAL_OFFSET_TABLE_'}
    report['history'].append(dict(broken_islands=broken))
    if linked.returncode or broken or providers!=expected:
        pc_islands.configure(records,[]);output.write_bytes(saved);map_file.write_bytes(saved_map)
        report.update(after=before,saved={k:0 for k in before},converted_calls=0)
        return disabled,rom,report
    after=pc_islands.sizes(image)
    report.update(accepted=True,after=after,saved={k:before[k]-after[k] for k in before},
        converted_calls=len(chosen),remaining_islands=len(plans),two_hops_checked=True,providers_preserved=True)
    return disabled-chosen,rom|chosen,report

rows=[]
for case in ['call','tail','tail-restore','local','far','pointer','return-address','backward','bad-placement','chain-two','chain-four']:
 directory=OUT/case;directory.mkdir(exist_ok=True)
 source='.section .text.start,"ax"\n.globl _start\n_start:\n lea 0x80000000,%a5\n lea stack+256,%sp\n lea report,%a4\n'
 if case=='pointer':source+='\tmove.l target@GOT(%a5),%d2\n'
 for ccr in range(32):
  source+=' moveq #7,%d0\n moveq #9,%d1\n move.l %d1,%a2\n'
  source+=f' move.w #{ccr},%ccr\n jsr f\n move.w %sr,%d3\n and.l #31,%d3\n move.l %d0,(%a4)+\n move.l %d3,(%a4)+\n move.l %sp,(%a4)+\n move.l %a2,(%a4)+\n'
 source+=' moveq #4,%d0\n moveq #1,%d1\n move.l #report,%d2\n move.l #512,%d3\n trap #0\n moveq #1,%d0\n moveq #0,%d1\n trap #0\n.section .text.f,"ax"\n.globl f\n.type f,@function\nf:\n'
 if case=='tail-restore':source+='\tmove.l %a5,-(%sp)\n'
 source+='\tmove.l target@GOT(%a5),%a0\n'
 if case=='tail-restore':source+='\tmove.l (%sp)+,%a5\n'
 source+='\tjmp (%a0)\n' if case.startswith('tail') else '\tjsr (%a0)\n'
 if not case.startswith('tail'):
  source+='f_after:\n'
  if case=='return-address':source+=' sub.l #f_after,%d0\n'
  source+=' rts\n'
 source+='.size f,.-f\n'
 target='.section .text.target,"ax"\n'+('' if case=='local' else '.globl target\n')+'.type target,@function\ntarget:\n'
 if case=='return-address':target+=' move.l (%sp),%d0\n'
 target+=' rts\n.size target,.-target\n'
 if case=='local':source+=target
 source+='.data\nstack: .space 256\nreport: .space 512\n.section .note.GNU-stack,"",@progbits\n'
 record=adapter.make_record(source,directory/'main.o');obj=directory/'main.o'
 disabled={s['label'] for s in record['sites']};assert adapter.compile_record(record,obj,disabled).returncode==0
 mid=directory/'middle.o';asm=directory/'middle.s';asm.write_text('.section .text.middle,"ax"\nnop\n'+(' .space 16382\n' if case=='chain-two' else '')+(''.join('.section .text.m'+str(i)+',"ax"\nnop\n' for i in range(2,5)) if case=='chain-four' else ''));subprocess.run([adapter.CC,'-m68000','-c',str(asm),'-o',str(mid)],check=True)
 targetobj=obj if case=='local' else directory/'target.o'
 if case!='local':
  asm=directory/'target.s';asm.write_text(target+'\n.section .note.GNU-stack,"",@progbits\n');subprocess.run([adapter.CC,'-m68000','-c',str(asm),'-o',str(targetobj)],check=True)
 groups=[dict(id='g0',selector=str(obj),provider=str(obj),bulk=False,origin='main.o'),dict(id='g1',selector=str(mid),provider=str(mid),bulk=False,origin='middle.o')]
 if targetobj!=obj:groups.append(dict(id='g2',selector=str(targetobj),provider=str(targetobj),bulk=False,origin='target.o'))
 else:groups.append(dict(id='g2',selector=str(obj),provider=str(obj),bulk=False,origin='main.o-target'))
 text='ENTRY(_start)\nSECTIONS { .rom 0x10000 : {\n'
 layout=[(0,'.text.start .text.f',None),(1,'.text.middle','0x6000'),(2,'.text.target','0x11000' if case in {'far','chain-two'} else '0xc000')]
 if case=='backward':layout=[(2,'.text.target',None),(1,'.text.middle','0x6000'),(0,'.text.start .text.f','0xc000')]
 if case=='chain-four':
  target_group=groups.pop()
  for i in range(2,5):groups.append(dict(id='g'+str(i),selector=str(mid),provider=str(mid),bulk=False,origin='middle.o'))
  target_group['id']='g5';groups.append(target_group)
  layout=[(0,'.text.start .text.f',None),(1,'.text.middle','0x6000'),(2,'.text.m2','0xc000'),(3,'.text.m3','0x12000'),(4,'.text.m4','0x18000'),(5,'.text.target','0x1e000')]
 for n,sections,address in layout:
  if address:text+='        . = '+address+';\n'
  text+='        HIDDEN(__bw_group_g'+str(n)+'_start = .);\n        '+groups[n]['selector']+'('+sections+')\n        HIDDEN(__bw_group_g'+str(n)+'_end = .);\n'
 text+=' } .got 0x80000000 : { *(.got.plt) *(.got .got.*) } .data 0x80001000 : { *(.data) } __os3k_got_size = SIZEOF(.got); __os3k_ram_size = SIZEOF(.got)+SIZEOF(.data); __os3k_rom_size = SIZEOF(.rom)+SIZEOF(.got); }\n'
 script=directory/'layout.lds';script.write_text(text)
 elf=directory/'test.elf';mapfile=directory/'test.map';inputs=[str(obj),str(mid)]+([] if targetobj==obj else [str(targetobj)])
 command=['-T',str(script),*inputs,'--emit-relocs','-o',str(elf)]
 subprocess.run([adapter.LD,*command,'--cref','-Map',str(mapfile)],check=True,capture_output=True)
 original=subprocess.run(['qemu-m68k','-cpu','m68000',str(elf)],check=True,capture_output=True).stdout
 original_plan=pc_islands.plan
 if case=='bad-placement':
  def misplaced(*args,**kwargs):
   plans,info=original_plan(*args,**kwargs)
   for p in plans:p['boundary']=dict(group='g2',side='end',address=p['boundary']['address'])
   return plans,info
  pc_islands.plan=misplaced
 records=[(record,obj,None)];disabled_new,rom,report=attempt(records,groups,[g['id'] for g in groups],command,elf,mapfile,directory,adapter.compile_record,adapter.overflow_sites,disabled,set(),0,lambda _:[])
 pc_islands.plan=original_plan
 optimized=subprocess.run(['qemu-m68k','-cpu','m68000',str(elf)],check=True,capture_output=True).stdout
 assert len(original)==512 and original==optimized,(case,report)
 required_depth={'chain-two':2,'chain-four':4}.get(case,1)
 expected=case not in {'far','pointer','bad-placement'} and required_depth<=int(os.environ.get('OS3K_ISLAND_MAX_DEPTH','2'))
 assert report['accepted']==expected,(case,report)
 if expected:
  assert report['converted_calls']==1 and report['remaining_islands']==({'chain-two':2,'chain-four':4}.get(case,1))
  assert report['after']['got']==0 and report['before']['got']>0
  assert report['two_hops_checked'] and report['providers_preserved']
 if case=='return-address':assert all(int.from_bytes(optimized[i:i+4],'big')==0 for i in range(0,512,16))
 rows.append(dict(case=case,states=32,report=report));print(case,report['accepted'],report['saved'],flush=True)
(OUT/'results.json').write_text(json.dumps(rows,indent=2)+'\n')
print('PASS',32*len(rows),'68000 CCR/value/stack states, normal/tail/local calls, return address and GOT fallbacks')

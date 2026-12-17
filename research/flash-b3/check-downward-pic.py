"""Check both family loaders without linker relaxation, before installation."""
from pathlib import Path
import re, runpy, subprocess, tempfile
here = Path(__file__).resolve().parent
env = runpy.run_path(str(here/'check-downward-locator.py'))

def run(name, *args):
    return subprocess.check_output([env['tools']/('m68k-elf-'+name), *args], text=True, cwd=tmp)

with tempfile.TemporaryDirectory() as tmp:
    for family in ('AS','NEO'):
        for source in ('downward-audit.c','downward-family.S'):
            for name, path in [('entry','downward-entry.S'),('loader',source)]:
                run('gcc', *env['flags'], '-DAUDIT','-DDWN4_AUTO','-DSHARED_FRAME','-D'+family,
                    '-c',here/path,'-o',name+'.o')
                rel = run('objdump','-r',name+'.o')
                for kind in re.findall(r'R_68K_\w+',rel):
                    assert kind in ('R_68K_PC16','R_68K_PC32'),rel
            images=[]
            for start in (0x400000,0x403000,0x405000):
                Path(tmp,'link.ld').write_text('SECTIONS { .text '+hex(start)+
                    ' : { *(.entry) *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.os3k.groups) } }')
                run('ld','--no-relax','-z','noexecstack','--gc-sections','-e','RecoveryBootstrapEntry',
                    '-T','link.ld','entry.o','loader.o','-o','shim')
                assert not run('nm','-u','shim').strip()
                run('objcopy','-O','binary','shim','shim.bin')
                images.append(Path(tmp,'shim.bin').read_bytes())
                dis=run('objdump','-d','shim')
                a5=[line for line in dis.splitlines() if '%a5' in line]
                if start==0x400000: print(family,source,len(images[-1]),a5)
                assert not a5, a5
            assert len(set(images))==1
            print('PASS identical bytes at three addresses, PC-relative relocations only')

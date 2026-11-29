"""Execute adjacent folds/tail calls and range fallback on a real 68000."""
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'tools'))
import relative_calls as adapter
import operand_folding
from elf_reader import Image

OUT = ROOT/'tests/qemu/build/operand-folding'
OUT.mkdir(parents=True, exist_ok=True)
os.environ.update(OS3K_A5_CLEANUP='0', OS3K_ASM_LIVENESS='0', OS3K_FOLD='1')


def run(args, **kwargs):
    return subprocess.run([str(x) for x in args], check=True, capture_output=True, **kwargs)


CASES = [
    ('load', 'move.l (%a0),%d0'),
    ('zero-field', 'move.l 0(%a0),%d0'),
    ('gap-field', 'moveq #11,%d1\n\tnop\n\tmove.l 14(%a0),%d0'),
    ('got-push', 'add.l target@GOT(%a5),%d0\n\tmove.l %d0,-(%sp)\n\tmove.l (%sp)+,%d1\n\tmove.l #0,%d0'),
    ('got-add', 'add.l target@GOT(%a5),%d0'),
    ('got-compare', 'cmp.l target@GOT(%a5),%d0'),
    ('got-compare-address', 'cmpa.l target@GOT(%a5),%a4'),
    ('field', 'move.l 12(%a0),%d0'),
    ('negative-field', 'move.w -2(%a0),%d0'),
    ('pointer', 'move.l (%a0),%a1\n\tmove.l (%a1),%d0'),
    ('pointer-self', 'move.l (%a0),%a0\n\tmove.l (%a0),%d0'),
    ('memory-dest', 'move.l (%a0),12(%a2)'),
    ('store', 'move.l %d0,12(%a0)'),
    ('immediate-store', 'move.l #123,12(%a0)'),
    ('test', 'tst.l 12(%a0)'),
    ('compare-immediate', 'cmp.l #456,12(%a0)'),
    ('bit', 'btst #2,12(%a0)'),
    ('alu', 'add.l 12(%a0),%d0'),
]
rows = []
for rom in [False, True]:
    for placement, address in [('near', 0x11000 if rom else 0x80001000),
                               ('far', 0x21000 if rom else 0x80009000),
                               ('field-boundary', 0x17ff8 if rom else 0x80007ffc)]:
        for name, operation in CASES:
            if rom and name in {'store', 'immediate-store'}: continue
            directory = OUT/('rom-' if rom else 'ram-')/(placement+'-'+name)
            directory.mkdir(parents=True, exist_ok=True)
            source = '.text\n.globl _start\n_start:\n lea stack+256,%sp\n lea 0x80000000,%a5\n lea report,%a4\n lea scratch,%a2\n'
            for ccr in range(32):
                source += (f' moveq #7,%d0\n moveq #9,%d1\n move.w #{ccr},%ccr\n jsr f\n'
                           ' move.w %sr,%d2\n and.l #31,%d2\n'
                           ' move.l %d0,(%a4)+\n move.l %d1,(%a4)+\n move.l %d2,(%a4)+\n move.l %sp,(%a4)+\n')
            source += (' moveq #4,%d0\n moveq #1,%d1\n move.l #report,%d2\n move.l #512,%d3\n trap #0\n'
                       ' moveq #1,%d0\n moveq #0,%d1\n trap #0\n.globl f\n.type f,@function\nf:\n'
                       '\tmove.l target@GOT(%a5),%a0\n\t'+operation+'\n\tmove.l #0,%a0\n\trts\n.size f,.-f\n'
                       '.section .target,"a'+('' if rom else 'w')+'"\n.word 321\ntarget:\n')
            arithmetic = name.startswith('got-')
            if arithmetic:
                source = source.replace('\tmove.l target@GOT(%a5),%a0\n', '')
            source += '.long pointee\n.long 123\n.long 234\n.long 456\n' if name.startswith('pointer') else '.long 42\n.long 123\n.long 234\n.long 456\n'
            source += ('.data\npointee: .long 789\nscratch: .space 32\nreport: .space 512\nstack: .space 256\n'
                       '.section .note.GNU-stack,"",@progbits\n')
            # All ROM references share the code output section, as in applets.
            record = adapter.make_record(source, directory/'input.o')
            if rom and placement == 'field-boundary':
                obj = directory/'layout.o'
                result = adapter.compile_record(record, obj, {s['label'] for s in record['sites']})
                assert result.returncode == 0, result.stderr
                target_place = str(Image(obj).values['f'] + 32758)
            else:
                target_place = f'0x{address-0x10000-2:x}'
            text = f'.text 0x10000 : {{ *(.text) '+(f'. = {target_place}; *(.target)' if rom else '')+' }'
            data = f'.data 0x{address-2:x} : {{ *(.target) *(.data) }}' if not rom else '.data 0x80001000 : { *(.data) }'
            script = directory/'test.lds'
            script.write_text('ENTRY(_start)\nSECTIONS { '+text+' .got 0x80000000 : { *(.got*) } '+data+' }\n')
            record = adapter.make_record(source, directory/'input.o')
            sites = record['sites']; assert len(sites) == 1, (name, sites)
            assert ('arithmetic' if arithmetic else 'fold') in sites[0], (name, sites)
            if name == 'got-push':
                assert sites[0].get('push_math'), sites
                assert '\tadd.l %d0,(%sp)' in adapter.render(record, set(), {sites[0]['label']} if rom else set())
                os.environ['OS3K_CLEANUP'] = '0'
                assert '\tadd.l %d0,(%sp)' not in adapter.render(record, set())
                os.environ['OS3K_CLEANUP'] = '1'
            outputs = []; sizes = []; fallbacks = []
            for mode in ['original', 'unfolded', 'folded']:
                os.environ['OS3K_FOLD'] = '0' if mode == 'unfolded' else '1'
                disabled = {s['label'] for s in sites} if mode == 'original' else set()
                obj = directory/(mode+'.o'); elf = obj.with_suffix('.elf')
                for iteration in range(3):
                    result = adapter.compile_record(record, obj, disabled, {s['label'] for s in sites} if rom else set())
                    assert result.returncode == 0, result.stderr
                    linked = subprocess.run([adapter.LD, '-T', str(script), str(obj), '--emit-relocs', '--noinhibit-exec', '-o', str(elf)], capture_output=True)
                    bad = adapter.overflow_sites(elf, {s['label'] for s in sites}) - disabled
                    if bad: disabled |= bad; continue
                    assert linked.returncode == 0, linked.stderr
                    break
                else: raise AssertionError('fallback failed')
                outputs.append(run(['qemu-m68k', '-cpu', 'm68000', elf]).stdout)
                if mode == 'folded':
                    expected_fallback = (placement == 'far' or
                        (placement == 'field-boundary' and sites[0].get('fold', {}).get('field', 0) > 8))
                    # RAM-only operand forms still use LEA for ROM, so the
                    # field displacement is not part of the short reference.
                    if rom and not sites[0].get('fold', {}).get('pc', True):
                        expected_fallback = placement == 'far'
                    assert bool(disabled) == expected_fallback, (rom, placement, name, disabled)
                    marker = sites[0]['label']+'__ea'
                    expect_fold = not arithmetic and not disabled and (not rom or sites[0].get('fold', {}).get('pc', True))
                    assert (marker in Image(elf).values) == bool(expect_fold)
                sizes.append(Image(elf).values.get('f'))
                fallbacks.append(bool(disabled))
            assert len(outputs[0]) == 512 and outputs[0] == outputs[1] == outputs[2], (rom, placement, name)
            rows.append({'ROM': rom, 'placement': placement, 'case': name, 'fallback': fallbacks[2], 'states': 32})

# The six-byte stack fold requires both a dead result and dead NZVC.
for following in ['move.l %d0,%d1', 'move.w #0,%d0\n\tmove.l %d0,%d1', 'scs %d1\n\tmoveq #0,%d0']:
    text = '.type f,@function\nf:\n\tadd.l g@GOT(%a5),%d0\n\tmove.l %d0,-(%sp)\n\t'+following+'\n\trts\n.size f,.-f\n'
    assert not adapter.make_record(text, OUT/'push-negative.o')['sites'][0].get('push_math')

# A sibling call keeps the original return address, so BRA must replace JMP.
source = '.text\n.globl _start\n_start:\n lea 0x80000000,%a5\n jsr f\n move.l %d0,%d1\n moveq #1,%d0\n trap #0\n.globl f\n.type f,@function\nf:\n\tmove.l callee@GOT(%a5),%a0\n\tjmp (%a0)\n.size f,.-f\ncallee:\n moveq #0,%d0\n rts\n'
for frame in [False, True]:
    text = source
    if frame:
        text = text.replace('f:\n', 'f:\n\tmove.l %a5,-(%sp)\n').replace('\tjmp (%a0)', '\tmove.l (%sp)+,%a5\n\tjmp (%a0)')
    record = adapter.make_record(text, OUT/('tail-frame.o' if frame else 'tail.o'))
    assert record['sites'][0]['tail']
    script = OUT/'tail.lds'
    script.write_text('ENTRY(_start)\nSECTIONS { .text 0x10000 : { *(.text) } .got 0x80000000 : { *(.got*) } }\n')
    for disabled in [set(), {record['sites'][0]['label']}]:
        obj = OUT/'tail.o'; result = adapter.compile_record(record, obj, disabled); assert result.returncode == 0, result.stderr
        elf = obj.with_suffix('.elf'); run([adapter.LD, '-T', script, obj, '-o', elf]); run(['qemu-m68k', '-cpu', 'm68000', elf])
    far_source = text.replace('callee:\n', '.space 70000\ncallee:\n')
    far_record = adapter.make_record(far_source, OUT/'tail-far.o')
    obj = OUT/'tail-far.o'
    assert adapter.compile_record(far_record, obj, set()).returncode != 0
    assert adapter.compile_record(far_record, obj, {far_record['sites'][0]['label']}).returncode == 0
    elf = obj.with_suffix('.elf'); run([adapter.LD, '-T', script, obj, '-o', elf]); run(['qemu-m68k', '-cpu', 'm68000', elf])
# Address live after dereference, indexed/updating EA, and label boundaries stay unchanged.
for use, following in [('move.l (%a0),%d0', 'move.l %a0,%d1'), ('move.l (%a0)+,%d0', ''), ('move.l (%a0,%d1.l),%d0', ''), ('.Lboundary:\n\tmove.l (%a0),%d0', '')]:
    text = '.type f,@function\nf:\n\tmove.l g@GOT(%a5),%a0\n\t'+use+'\n\t'+following+'\n\tmove.l #0,%a0\n\trts\n.size f,.-f\n'
    assert not adapter.make_record(text, OUT/'negative.o')['sites'][0].get('fold')
(OUT/'results.json').write_text(json.dumps(rows, indent=2)+'\n')
print('PASS', sum(r['states'] for r in rows), '68000 value/SP/CCR states; ROM/RAM field and pointer folds, range fallback, tail calls and conservative negatives')

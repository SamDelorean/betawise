#!/usr/bin/env python3
"""Native AS3000 BrainWise acceptance using independently composed exact DDRAM."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
APP=Path(__file__).resolve().parents[1];REPO=APP.parents[1];ROOT=REPO.parent
FIELDS=['random','score','hits','misses','elapsed','motion','spawn','lock','enemies','input','mode','topic','difficulty','menu_row','lives','lanes','input_length','beam_lane','beam_x','beam_ms','activity','wave','wave_hits','boss','boss_ms','round']
EFIELDS=['expression','answer','x','width','height','active','explosion_ms']
TOPICS=['Addition','Subtraction','Multiplication','Division','Fractions','Powers','Mixed']
def evaluate_expression(text):
    from fractions import Fraction
    import ast
    def evaluate(node):
        if isinstance(node, ast.Constant):
            return Fraction(node.value)
        if isinstance(node, ast.UnaryOp):
            return -evaluate(node.operand)
        left, right = evaluate(node.left), evaluate(node.right)
        operations = {ast.Add: lambda: left + right, ast.Sub: lambda: left - right,
                      ast.Mult: lambda: left * right, ast.Div: lambda: left / right,
                      ast.Pow: lambda: left ** int(right)}
        return operations[type(node.op)]()
    return evaluate(ast.parse(text.replace('^', '**'), mode='eval').body)

def reference(s,h=None,cells=None):
    from as3000_reference import math_rows
    return math_rows(s,h,cells)
def run(out,prepare=False,play=False,word_games=False,thesaurus=False):
    subprocess.run(['make','-s','-C',str(APP),'PLATFORM=as3000'],check=True)
    image=APP/'build/as3000/BrainWise.OS3KApp';cross=REPO/'toolchain/build/install/bin/m68k-elf-'
    names=FIELDS+['enemy_'+k for k in EFIELDS]+['size','enemy_size']+['hunt_'+k for k in ['cells','seed','eaten','target','cursor','round','hop_ms','chomp_ms','origin','facing','chomp_cell','feedback']]+['hunt_size','view_initialized']
    values=['offsetof(BWGame,'+k+')' for k in FIELDS]+['offsetof(BWEnemy,'+k+')' for k in EFIELDS]+['sizeof(BWGame)','sizeof(BWEnemy)']+['offsetof(BWHunt,'+k+')' for k in ['cells','seed','eaten','target','cursor','round','hop_ms','chomp_ms','origin','facing','chomp_cell','feedback']]+['sizeof(BWHunt)','offsetof(BWView,initialized)']
    import word_native
    names+=word_native.NAMES;values+=word_native.VALUES
    (out/'layout.c').write_text('#include <stddef.h>\n#include "NumberHunt.h"\n#include "MathDefenseDisplay.h"\n#include "WordGames.h"\nconst unsigned short offsets[]={'+','.join(values)+'};\n')
    subprocess.run([str(cross)+'gcc','-DBW_AS3000=1','-DBW_CACHE_BITMAPS=0','-I'+str(APP),'-c',str(out/'layout.c'),'-o',str(out/'layout.o')],check=True)
    subprocess.run([str(cross)+'objcopy','-O','binary','-j','.rodata',str(out/'layout.o'),str(out/'layout.bin')],check=True)
    layout=dict(zip(names,struct.unpack('>'+str(len(names))+'H',(out/'layout.bin').read_bytes())))
    symbols={p[2]:int(p[0],16)&0x7fffffff for l in subprocess.check_output([str(cross)+'nm',str(image.with_suffix('.elf'))],text=True).splitlines() if len(p:=l.split())==3}
    r=next(r for r in json.loads((REPO/'research/abi-audit/rom-inventory.json').read_text()) if r['name']=='as3000')
    rom=ROOT/r['path'];assert hashlib.sha256(rom.read_bytes()).hexdigest()==r['sha256']
    romdir=out/'roms/asma3k';romdir.mkdir(parents=True)
    (romdir/'os3krom.os3kos').symlink_to(rom)
    (romdir/'smallos3krom.os3kos').symlink_to(ROOT/'mame/roms/asma3k/smallos3krom.os3kos')
    if thesaurus:
        with (out/'seed.log').open('w') as log:
            subprocess.run([str(ROOT/'mame/mame'),'asma3k','-rompath',str(out/'roms')+';'+str(ROOT/'mame/roms'),'-nvram_directory',str(out/'nvram'),'-cfg_directory',str(out/'cfg'),'-applet',str(ROOT/'Ghidra/Alphasmart 3000/SmartApplets/Thesaurus Small USA.OS3KApp'),'-video','none','-sound','none','-nothrottle','-seconds_to_run','1', '-noreadconfig'],stdout=log,stderr=subprocess.STDOUT,env={**os.environ,'SDL_VIDEODRIVER':'dummy'},timeout=60,check=True, cwd=out.resolve())
    if prepare:
        import shlex
        command=[str(ROOT/'mame/mame'),'asma3k','-rompath',str(out/'roms')+';'+str(ROOT/'mame/roms'),'-nvram_directory',str(out/'nvram'),'-cfg_directory',str(out/'cfg'),'-applet',str(image),'-window','-resolution','1200x240','-nofilter','-skip_gameinfo', '-noreadconfig']
        print('Disposable AS3000 manual session:',out)
        print(shlex.join(command))
        if play:subprocess.run(command,check=True, cwd=out.resolve())
        return
    checks=[
      dict(name='practice menu',expect=dict(mode=0,topic=0,activity=0)),
      dict(name='choose powers',keys=['Cursor Right']*5+['Cursor Down']+['Cursor Right']*2+['Cursor Up'],expect=dict(mode=0,topic=5,difficulty=2)),
      dict(name='four power lanes',text='\r',seed=1,min_active=4,expect=dict(mode=1,lanes=4,lives=3,hits=0)),
      dict(name='power auto-zap and explosion',answer=True,math_burst=True,expect=dict(mode=1,hits=1,score=30)),
      dict(name='timer progress without Enter',idle_progress=1200,expect=dict(mode=1,hits=1)),
      dict(name='pause powers',keys=['Esc'],expect=dict(mode=2)),
      dict(name='resume powers',text=' ',expect=dict(mode=1)),
      dict(name='pause again',text=' ',expect=dict(mode=2)),
      dict(name='practice return',keys=['Esc'],expect=dict(mode=0,topic=5)),
      dict(name='choose fractions',keys=['Cursor Left'],expect=dict(mode=0,topic=4)),
      dict(name='fraction lanes',text='\r',seed=2,min_active=4,expect=dict(mode=1,lanes=4,lives=3,hits=0)),
      dict(name='fraction auto-zap',answer=True,expect=dict(mode=1,hits=1,score=30)),
      dict(name='pause fractions',keys=['Esc'],expect=dict(mode=2)),
      dict(name='leave fractions',keys=['Esc'],expect=dict(mode=0)),
      dict(name='choose hunt',keys=['Cursor Up'],expect=dict(mode=0,menu_row=0)),
      dict(name='hunt selector',keys=['Cursor Right','Cursor Down','Cursor Right'],expect=dict(mode=0,activity=1,topic=5)),
      dict(name='twelve hunt cells',text='\r',seed=41,expect=dict(mode=1,activity=1,lives=3,hits=0)),
      dict(name='hunt correct',pick=True,expect=dict(mode=1,hits=1,score=30)),
      dict(name='hunt wrong',pick=False,expect=dict(mode=1,misses=1,lives=2)),
      dict(name='hunt pause',keys=['Esc'],expect=dict(mode=2)),
      dict(name='applet menu return',keys=['Enter','Home'],text='\r',expect=dict(mode=2,activity=1,lives=2,hits=1)),
      dict(name='refresh restores borrowed records',refresh=True,expect=dict(mode=2,lives=2,hits=1)),
      dict(name='resume hunt',text=' ',expect=dict(mode=1)),
      dict(name='second wrong',pick=False,expect=dict(mode=1,lives=1)),
      dict(name='hunt loss',pick=False,expect=dict(mode=3,lives=0)),
      dict(name='hunt retry',text='\r',expect=dict(mode=1,lives=3,hits=0,score=0)),
      dict(name='pause retry',keys=['Esc'],expect=dict(mode=2)),
      dict(name='retry menu',keys=['Esc'],expect=dict(mode=0)),
      dict(name='return to defense',keys=['Cursor Up','Cursor Left'],expect=dict(mode=0,activity=0)),
      dict(name='restart defense',text='\r',expect=dict(mode=1,activity=0,lanes=4,lives=3)),
      dict(name='mixed hunt menu',keys=['Esc','Esc','Cursor Right','Cursor Down','Cursor Right'],expect=dict(mode=0,activity=1,topic=6)),
      dict(name='mixed negative powers',text='\r',seed=65,expect=dict(mode=1,activity=1,lives=3,hits=0)),
      dict(name='mixed collect',pick=True,expect=dict(mode=1,hits=1,score=30)),
      dict(name='mixed standard menu',keys=['Esc','Esc','Cursor Down','Cursor Left','Cursor Up'],expect=dict(mode=0,activity=1,topic=6,difficulty=1)),
      dict(name='mixed standard three matches',text='\r',seed=71,expect=dict(mode=1,activity=1,lives=3,hits=0)),
      dict(name='restore challenge menu',keys=['Esc','Esc','Cursor Down','Cursor Right','Cursor Up'],expect=dict(mode=0,difficulty=2)),
    ]
    checks += [dict(name='boss menu',keys=['Cursor Up','Cursor Left','Cursor Down']+['Cursor Left']*6,expect=dict(mode=0,topic=0,activity=0)),
               dict(name='boss wave start',text='\r',seed=101,expect=dict(mode=1,boss=0,wave=0,hits=0,score=0))]
    checks += [dict(name=f'wave fact {i}',answer=True,expect=dict(mode=1,boss=0,wave=0,hits=i,score=30*i)) for i in range(1,10)]
    checks += [
        dict(name='boss shields',answer=True,expect=dict(mode=1,boss=1,wave=0,hits=10,score=300,lanes=2)),
        dict(name='boss first shield explosion',answer=True,math_burst=True,lane=0,expect=dict(mode=1,boss=1,hits=11,score=330)),
        dict(name='boss core',answer=True,lane=1,expect=dict(mode=1,boss=2,hits=12,score=360,lanes=1)),
        dict(name='bonus countdown without Enter',idle_progress=1200,expect=dict(mode=1,boss=2)),
        dict(name='pause core',keys=['Esc'],expect=dict(mode=2,boss=2)),
        dict(name='core refresh',refresh=True,expect=dict(mode=2,boss=2)),
        dict(name='resume core',text=' ',expect=dict(mode=1,boss=2)),
        dict(name='boss bonus and explosion',answer=True,math_burst=True,expect=dict(mode=1,boss=3,hits=13,score=690)),
        dict(name='math wave complete card',expect=dict(mode=1,boss=4,wave=1,round=2,hits=13,score=690)),
        dict(name='next wave',expect=dict(mode=1,boss=0,wave=1,hits=13,score=690)),
    ]
    checks += [
        dict(name='standard multiplication menu',keys=['Esc','Esc','Cursor Right','Cursor Right','Cursor Down','Cursor Left'],expect=dict(mode=0,topic=2,difficulty=1)),
        dict(name='standard multiplication start',text='\r',seed=73,expect=dict(mode=1,hits=0,score=0)),
    ]
    checks += [dict(name=f'multiplication fact {i}',answer=True,expect=dict(mode=1,hits=i)) for i in range(1,11)]
    checks += [
        dict(name='multiplication first shield',answer=True,lane=0,expect=dict(mode=1,boss=1,hits=11)),
        dict(name='multiplication optional bonus',answer=True,lane=1,expect=dict(mode=1,boss=2,hits=12)),
        dict(name='skip optional bonus',text='\r',expect=dict(mode=1,boss=4,hits=12,lives=3,score=240,round=2)),
        dict(name='skipped bonus advances automatically',expect=dict(mode=1,boss=0,hits=12,lives=3,score=240,round=2)),
    ]
    checks += [
        dict(name='multiplication hunter menu',keys=['Esc','Esc','Cursor Up','Cursor Up','Cursor Right'],expect=dict(mode=0,activity=1,topic=2,difficulty=1)),
        dict(name='multiplication multiple matches',text='\r',seed=5,expect=dict(mode=1,activity=1,hits=0)),
        dict(name='first multiplication equivalent',pick=True,expect=dict(mode=1,hits=1)),
        dict(name='second multiplication equivalent',pick=True,expect=dict(mode=1,hits=2)),
        dict(name='third multiplication equivalent',pick=True,expect=dict(mode=1,hits=3)),
    ]
    if word_games:checks=word_native.checks(thesaurus,True)
    widths={k:4 if k in FIELDS[:8] else 2 if k in ['beam_x','beam_ms','boss_ms','round'] else 1 for k in FIELDS}
    def lua(v):
        if isinstance(v,bool):return str(v).lower()
        if isinstance(v,str):return json.dumps(v)
        if isinstance(v,list):return '{'+','.join(map(lua,v))+'}'
        if isinstance(v,dict):return '{'+','.join('['+lua(k)+']='+lua(x) for k,x in v.items())+'}'
        return str(v)
    (out/'checks.json').write_text(json.dumps(checks))
    (out/'run.lua').write_text('\n'.join(k+'='+lua(v) for k,v in dict(output=str(out),symbols=symbols,layout=layout,widths=widths,checks=checks).items())+'\n'+(APP/'tests/AS3000Harness.lua').read_text())
    with (out/'mame.log').open('w') as log:
        subprocess.run([str(ROOT/'mame/mame'),'asma3k','-rompath',str(out/'roms')+';'+str(ROOT/'mame/roms'),'-nvram_directory',str(out/'nvram'),'-cfg_directory',str(out/'cfg'),'-applet',str(image),'-video','none','-sound','none','-nothrottle','-seconds_to_run','600','-autoboot_delay','0','-autoboot_script',str(out/'run.lua'), '-noreadconfig'],stdout=log,stderr=subprocess.STDOUT,env={**os.environ,'SDL_VIDEODRIVER':'dummy'},timeout=600,check=True, cwd=out.resolve())
    log=(out/'mame.log').read_text(encoding='latin1');assert 'PASS AS3000 BrainWise complete' in log and 'FAIL' not in log,log[-3000:]
    right_edge_seen = False
    timer_summary=next(line for line in log.splitlines() if line.startswith('PASS timer ownership:'))
    print(timer_summary)
    for index,c in enumerate(checks,1):
        raw=(out/f'state-{index:02}.bin').read_bytes()
        s={k:int.from_bytes(raw[layout[k]:layout[k]+widths[k]],'big') for k in widths if k not in ['enemies','input']}
        s['input']=raw[layout['input']:layout['input']+5].split(b'\0')[0].decode();s['enemies']=[]
        for i in range(4):
            p=layout['enemies']+i*layout['enemy_size'];e={}
            for k in EFIELDS:
                a=p+layout['enemy_'+k];n=48 if k=='expression' else 5 if k=='answer' else 1 if k=='active' else 2
                b=raw[a:a+n];e[k]=b.split(b'\0')[0].decode() if k in ['expression','answer'] else int.from_bytes(b,'big')
            s['enemies'].append(e)
        assert all(s[k]==v for k,v in c['expect'].items())
        h=cells=None
        if s['activity']==1 and s['mode']:
            raw=(out/f'hunt-{index:02}.bin').read_bytes()
            h={k:int.from_bytes(raw[layout['hunt_'+k]:layout['hunt_'+k]+n],'big') for k,n in [('target',2),('round',1),('cursor',1),('eaten',4),('hop_ms',2),('chomp_ms',2),('origin',1),('facing',1),('chomp_cell',1),('feedback',1)]}
            raw=(out/f'cells-{index:02}.bin').read_bytes();cells=[raw[i*28:i*28+24].split(b'\0')[0].decode() for i in range(12)]
            assert all(len(c)<=7 for c in cells)
            minimum_matches = 2 if s['topic']==5 and not s['difficulty'] else 3
            assert sum(evaluate_expression(cell)==h['target'] for cell in cells)>=minimum_matches
            if s['topic']==6 and s['difficulty']==2:
                assert any('^-' in c for c in cells) and any('/' in c for c in cells)
        actual=(out/f'screen-{index:02}.txt').read_text(encoding='latin1')
        if s['activity']>=2 and s['mode']:
            from word_reference import rows
            w=word_native.decode((out/f'words-{index:02}.bin').read_bytes(),layout)
            word_native.vocabulary(w,s['activity']==3)
            assert all(w[k]==v for k,v in c.get('word_expect',{}).items()),(c,w)
            expected=rows(w,s)
        else:expected=reference(s,h,cells)
        if s['mode']==1 and s['activity'] in (0,2) and not s['boss']:
            right_edge_seen |= any(row[-1]!=' ' for row in actual.splitlines())
        assert actual==expected,(c['name'],repr(actual),repr(expected))
    if not word_games:assert right_edge_seen, 'no incoming target reached physical column 40'
    print(f'PASS AS3000: {len(checks)} native checkpoints, exact DDRAM, three stable samples, hidden cursor/controller flags, '+('word games, correction, synonym rounds, optional provider and refresh' if word_games else 'both math games, infix fractions/powers, focus and refresh recovery'))
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--output',type=Path);p.add_argument('--words',action='store_true');p.add_argument('--thesaurus',action='store_true');p.add_argument('--prepare-only',action='store_true');p.add_argument('--play',action='store_true',help='build and launch a fresh interactive session');a=p.parse_args();a.prepare_only=a.prepare_only or a.play
    if a.output:a.output.mkdir(parents=True,exist_ok=False);run(a.output.resolve(),a.prepare_only,a.play,a.words,a.thesaurus)
    elif a.prepare_only:run(Path(tempfile.mkdtemp(prefix='brainwise-as-play-')),True,a.play,a.words,a.thesaurus)
    else:
        with tempfile.TemporaryDirectory(prefix='brainwise-as3000-') as tmp:run(Path(tmp),word_games=a.words,thesaurus=a.thesaurus)

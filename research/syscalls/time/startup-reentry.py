#!/usr/bin/env python3
"""Native Neo 3.15 retained-RAM restart, startup selection and timer reset probe."""
from pathlib import Path
import importlib.util
import hashlib
import json
import os
import subprocess
import sys
import tempfile
HERE=Path(__file__).resolve().parent
REPO=HERE.parents[2]
spec=importlib.util.spec_from_file_location('memory_lifetime',HERE.parents[1]/'memory-allocation/modern-lifetime.py')
lifetime=importlib.util.module_from_spec(spec);spec.loader.exec_module(lifetime)
sys.path.insert(0,str(REPO/'tests/mame/asneo'))
from check import prepare_session

def main():
    subprocess.run(['make','-s','-C',str(REPO/'os3k')],stdout=subprocess.PIPE,stderr=subprocess.PIPE,check=True)
    firmware=REPO.parent/'Ghidra/Alphasmart Neo/SmartApplets'
    anchors = {
        'as3000': {0x4C73CA: '4eb9004cd0104eb9004cf55c',
                   0x4CF5D0: '42340800', 0x4CF600: '42b40806',
                   0x4CF610: '42b4080a', 0x4C076C: '33d000003556'},
        'neo_3_15': {0x41710C: '4eb90041ffb64eb900424670',
                     0x4246E4: '42340800', 0x424714: '42b40806',
                     0x424724: '42b4080a', 0x41077C: '33d0000035e6'},
    }
    for rom in json.loads((REPO/'research/abi-audit/rom-inventory.json').read_text()):
        if rom['name'] not in anchors: continue
        data=(REPO.parent/rom['path']).read_bytes()
        assert hashlib.sha256(data).hexdigest()==rom['sha256']
        for address, expected in anchors[rom['name']].items():
            expected=bytes.fromhex(expected);offset=address-rom['base']
            assert data[offset:offset+len(expected)]==expected,(rom['name'],hex(address))
        print('PASS static boot IRQ/timer-reset and startup-setting anchors:',rom['name'],flush=True)
    with tempfile.TemporaryDirectory(prefix='startup-reentry-')as temporary:
        out=Path(temporary);images=[]
        for ident in (0xa1ed,0xa1ee):
            folder=out/str(ident);folder.mkdir()
            blob,ram,symbols=lifetime.build_applet(folder,ident,HERE/'startup-reentry.c')
            images.append(folder/'applet/Lifetime.OS3KApp')
        emulator=REPO.parent/'mame/mame'
        prepare_session(out,firmware,'extra',emulator,images=[firmware/'alphawordplus.os3kapp',*images])
        names=('init_count','focus_count','lost_count','done','timer_record','trace','observed_flag','cancel_target','wait_base_before','wait_base_after','start_status','stopped_status','stopped_handle','BwProcessMessage','callback_code','startupWanted','startupRead','startupDispatched')
        source='local fields={'+','.join(f'{k}={symbols[k]}'for k in names)+'}\n'+(HERE/'startup-reentry.lua').read_text()
        (out/'probe.lua').write_text(source)
        result=subprocess.run([str(emulator),'asneo','-rompath',str(out/'roms'),'-nvram_directory',str(out/'nvram'),'-cfg_directory',str(out/'cfg'),'-video','none','-sound','none','-nothrottle','-seconds_to_run','120','-noreadconfig','-autoboot_delay','0','-autoboot_script',str(out/'probe.lua')],cwd=out,env={**os.environ,'SDL_VIDEODRIVER':'dummy'},stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True,timeout=180)
        assert result.returncode==0 and 'PASS startup reentry complete' in result.stdout and 'FAIL 'not in result.stdout,result.stdout[-4500:]
        print('\n'.join(line for line in result.stdout.splitlines()if line.startswith(('PASS','TRACE'))))
if __name__=='__main__':main()

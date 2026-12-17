#!/usr/bin/env python3
"""Test the eight-byte RAM reader, with seeded cache words, on Neo's CPU.

This does not qualify the emulator's native ID query or identify real hardware.
No user's saved RAM/flash is opened. No flash command is issued by the reader.
"""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
WS = ROOT.parent


def Check():
    subprocess.run(['make', '-s', '-C', str(HERE)], check=True)
    blob = (HERE/'build/CachedChipId.bin').read_bytes()
    assert blob.hex() == '7000303809b04e75' and len(blob) == 8
    records = json.loads((ROOT/'research/abi-audit/rom-inventory.json').read_text())
    record = next(r for r in records if r['name'] == 'neo_3_15')
    main = WS/record['path']
    assert hashlib.sha256(main.read_bytes()).hexdigest() == record['sha256']
    with tempfile.TemporaryDirectory(prefix='neo-cached-chip-') as temp:
        out = Path(temp)
        roms = out/'roms/asneo'
        roms.mkdir(parents=True)
        for name in ('os3kneorom.os3kos', 'smallos3kneorom.os3kos'):
            (roms/name).write_bytes((main.parent/name).read_bytes())
        script = out/'check.lua'
        script.write_text('local bytes={'+','.join(map(str, blob))+'}\n'+r'''
local cpu=manager.machine.devices[':maincpu']
local m=cpu.spaces.program
local code,done,stack=0x3d000,0x3d020,0x3e000
local values={0x2257,0xffff,0}
local fields={'D1','D2','D3','D4','D5','D6','D7','A0','A1','A2','A3','A4','A5','A6'}
local saved={};local stage=0;local started=0;local writes=0
local tap=m:install_write_tap(0x400000,0x7fffff,'no_probe_flash_writes',function()
 if stage>0 then writes=writes+1 end
end)
local function Begin(n)
 for i,b in ipairs(bytes) do m:write_u8(code+i-1,b) end
 m:write_u16(done,0x60fe);m:write_u32(stack,done)
 m:write_u16(0x9b0,values[n]);m:write_u32(0xfffff304,0x00ffffff)
 for i,f in ipairs(fields) do saved[f]=0x11550000+i*4;cpu.state[f].value=saved[f] end
 cpu.state.D0.value=0xfeedbeef
 cpu.state.SP.value=stack;cpu.state.SR.value=0x251f;cpu.state.PC.value=code
 started=manager.machine.time:as_double();stage=n
end
local function Step()
 if stage==0 then Begin(1);return end
 if stage>3 then return end
 if cpu.state.CURPC.value==done then
  assert(cpu.state.D0.value==values[stage],'zero-extended ID')
  assert(cpu.state.SP.value==stack+4,'stack return')
  for _,f in ipairs(fields) do assert(cpu.state[f].value==saved[f],f..' preserved') end
  local flags=values[stage]==0 and 4 or values[stage]>=0x8000 and 8 or 0
  assert(cpu.state.SR.value==0x2510+flags,'only MOVE condition codes changed')
  assert(m:read_u16(0x9b0)==values[stage],'cache unchanged')
  assert(writes==0,'no flash commands')
  print(string.format('PASS cached word %04X, D0/SP/registers/flags, zero flash writes',values[stage]))
  if stage<3 then Begin(stage+1) else stage=4;print('PASS cached chip reader complete');manager.machine:exit() end
 end
 assert(manager.machine.time:as_double()-started<2,'RAM reader deadline')
end
CachedChipSubscription=emu.add_machine_frame_notifier(function()
 local ok,err=pcall(Step)
 if not ok then print('FAIL cached chip reader: '..tostring(err));manager.machine:exit() end
end)
''')
        result = subprocess.run([str(WS/'mame/mame'), 'asneo', '-rompath', str(out/'roms'),
            '-nvram_directory', str(out/'nvram'), '-cfg_directory', str(out/'cfg'),
            '-video', 'none', '-sound', 'none', '-nothrottle', '-noreadconfig',
            '-autoboot_delay', '0', '-autoboot_script', str(script), '-seconds_to_run', '5'],
            cwd=out, env={**os.environ, 'SDL_VIDEODRIVER':'dummy'},
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=40)
        assert result.returncode == 0 and 'PASS cached chip reader complete' in result.stdout and 'FAIL ' not in result.stdout, result.stdout[-2500:]
        print('\n'.join(line for line in result.stdout.splitlines() if line.startswith('PASS ')))


if __name__ == '__main__': Check()

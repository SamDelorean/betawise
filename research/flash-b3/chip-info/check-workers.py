#!/usr/bin/env python3
"""Run the original Neo 3.15 NOR workers against disposable MAME flash."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
BETAWISE = HERE.parents[2]
WORKSPACE = BETAWISE.parent


def check(machine, device_id):
    inventory = json.loads((BETAWISE / 'research/abi-audit/rom-inventory.json').read_text())
    record = next(item for item in inventory if item['name'] == 'neo_3_15')
    firmware = WORKSPACE / record['path']
    assert hashlib.sha256(firmware.read_bytes()).hexdigest() == record['sha256']
    boot = firmware.with_name('smallos3kneorom.os3kos')
    assert hashlib.sha1(boot.read_bytes()).hexdigest() == '78a3bcbb81773335f69c8964ff8a114e0d7712cf'

    with tempfile.TemporaryDirectory(prefix='neo-nor-workers-') as temporary:
        run = Path(temporary)
        roms = run / 'roms/asneo'
        roms.mkdir(parents=True)
        shutil.copyfile(firmware, roms / 'os3kneorom.os3kos')
        shutil.copyfile(boot, roms / boot.name)
        if machine == 'asneo1':
            early = WORKSPACE / 'Ghidra/Alphasmart 3000/SmartApplets/SMALLOS3KNeoROM.OS3KOS'
            shutil.copyfile(early, roms / 'smallos3kneorom-2005.os3kos')
        if machine == 'asneo':
            (run / 'cfg').mkdir()
            (run / 'cfg/asneo.cfg').write_text('''<mameconfig version="10">
    <system name="asneo">
        <input>
            <port tag=":NOR_PROFILE" type="CONFIG" mask="1" defvalue="0" value="1" />
        </input>
    </system>
</mameconfig>
''')
        command = [
            str(WORKSPACE / 'mame/mame'), machine, '-noreadconfig', '-rompath', 'roms',
            '-cfg_directory', 'cfg', '-nvram_directory', 'nvram',
            '-video', 'none', '-sound', 'none', '-nothrottle', '-autoboot_delay', '0',
            '-autoboot_script', str(HERE / 'check-workers.lua'), '-seconds_to_run', '10',
        ]
        env = {**os.environ, 'SDL_VIDEODRIVER': 'dummy', 'NEO_NOR_TEST_ID': device_id}

        def run_probe(expected, reload=False):
            result = subprocess.run(
                command, cwd=run, env={**env, 'NEO_NOR_TEST_RELOAD': str(int(reload))},
                timeout=40, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                text=True, check=True,
            )
            assert 'FAIL ' not in result.stdout and expected in result.stdout, result.stdout
            print('\n'.join(line for line in result.stdout.splitlines() if line.startswith('PASS ')))

        run_probe('PASS original ROM')
        flash_path = run / 'nvram' / machine / 'flashnv'
        flash = flash_path.read_bytes()
        assert flash[0x70000:0x80000] == b'\xff' * 0x10000
        assert flash[0x80000:0x80002] == bytes.fromhex('abcd')
        print('PASS erased sector and programmed neighbor persisted in disposable NVRAM')
        if machine == 'asneo1':
            assert not flash_path.with_name('amdflash').exists()
            assert len(flash) == 0x200000
            flash_path.write_bytes(flash + b'\xff' * 0x200000)
            run_probe('PASS Neo 1 reloaded legacy flashnv contents', reload=True)


if __name__ == '__main__':
    check('asneo1', '2249')
    check('asneo', '2257')

"""Known answers and chunk continuation on the pinned 68000 compiler."""
from pathlib import Path
import runpy
import subprocess
import tempfile
import zlib

here = Path(__file__).resolve().parent
env = runpy.run_path(str(here / 'check-downward-locator.py'))
probe = r'''
#include "downward-crc.c"
extern D check_crc(const U *, D);
/* The loader entry is linked for its CRC implementation only. */
const uint32_t InstalledBounds[3] = {0};
static Cache table;
static const U digits[] = "123456789";

int main(void) {
    init(&table);
    static const U erased[] = {255,255,255,255};
    blank(&table, 4);
    if (table.crc != check_crc(erased, 4)) return 4;
    if (check_crc(digits, 0) != 0 || check_crc(digits, 9) != 0xcbf43926u)
        return 1;
    if (feed(&table, digits, 0, 0) != 0)
        return 2;
    for (D i = 0; i <= 9; ++i) {
        D prefix = feed(&table, digits, i, 0);
        if (prefix != check_crc(digits, i) ||
            feed(&table, digits + i, 9 - i, prefix) != 0xcbf43926u)
            return 3;
    }
    return 0;
}
'''
assert zlib.crc32(b'123456789') == 0xcbf43926
with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    (folder / 'probe.c').write_text(probe)
    for platform in ('AS', 'NEO'):
        subprocess.run([env['tools'] / 'm68k-elf-gcc', *[flag for flag in env['flags'] if flag != '-mpcrel'], '-D'+platform,
                        '-DDWN4_AUTO',
                        '-DHOST_TEST', '-DSAMPLE', '-DFAST_CRC', '-I'+str(here),
                        '-c', here / 'downward-audit.c', 'probe.c'], cwd=folder, check=True)
        subprocess.run(['m68k-linux-gnu-gcc', '-static', '-Wl,-z,noexecstack',
                        'probe.o', 'downward-audit.o', '-o', 'test'], cwd=folder, check=True)
        subprocess.run(['qemu-m68k', './test'], cwd=folder, check=True)
        print('PASS', platform, 'empty, 123456789, all 10 split points')

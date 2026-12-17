"""Inspect the private SC 3.8 boot trailer and execute the native validator.
All remapping is in disposable RAM. No device access or firmware output."""
from pathlib import Path
import hashlib, json, struct, subprocess, tempfile

root = Path(__file__).resolve().parents[2]
catalog = root / 'research/syscalls/display/rasterop-discovery/intermediate-roms.json'
sc = next(r for r in json.loads(catalog.read_text()) if r['name'] == 'neo_3_8_sc')
def read(prefix):
    data = (root.parent / sc[prefix+'path']).read_bytes()
    assert hashlib.sha256(data).hexdigest() == sc[prefix+'sha256']
    return data

small, package = read('small_'), read('')
base = 0x400000
flash = bytearray(b'\xff' * 0x200000)
flash[:len(small)] = small
cursor = 0
segments = []
for at in range(0x50,0x70,8):
    address, length = struct.unpack_from('>II',package,at)
    if not address: break
    n = (length + 1023) & ~1023
    flash[address-base:address-base+n] = package[cursor:cursor+n]
    cursor += n
    segments.append((address,n))
assert cursor == len(package)
assert segments == [(0x410000,0x40000),(0x406000,1024),(0x5ffc00,1024)]
def get(a,n):
    return bytes(flash[a-base:a-base+n])

# Scan every byte offset, including unaligned data. No 68000 PC-relative
# displacement can reach this distant interval from main or SmallROM.
hits = {}
for start,n in [(base,len(small)),*segments]:
    data = get(start,n)
    for i in range(n-3):
        v = int.from_bytes(data[i:i+4],'big')
        if 0x5ffc00 <= v < 0x600000:
            hits[start+i] = v
assert hits == {0x401228:0x5fffc0,0x401254:0x5fffa2,0x40132a:0x5fff98,
                0x401ba8:0x5fffc0,0x410060:0x5ffc00}, hits
assert get(0x40120a,22).hex() == '61164a00660c4eb9004013304eb9004015b06100010a'
assert get(0x401328,8).hex() == '4eb9005fff984e75'
assert get(0x401222,6).hex() == '48e70118287c'
assert get(0x401252,2).hex() == '4eb9'
assert get(0x401ba6,2).hex() == '287c'
assert get(0x401bb2,2).hex() == '7040'
assert get(0x401bb8,8).hex() == '16d44240101cde40'
assert get(0x44ff98,16) == get(0x5fff98,16) == bytes.fromhex('027cf0ff4ef9004100824ef9004135d4')
assert get(0x4135d4,12).hex() == '227c0044ffc0207c00406000'
assert get(0x44fc00,1012) == get(0x5ffc00,1012)
assert get(0x44fff4,12) == b'\xff'*12 and get(0x5ffff4,12) == bytes(12)
# The native allocator excludes this sector on the supplied SmallROM
# paired with a 2 MiB chip. Larger capacities use the full device end.
assert get(0x400414,1)==b'\0'
assert get(0x417248,10).hex() == '23fc0045000000000e88'
assert get(0x417258,18).hex() == '0c86002000006312203c00400000d0862880'
assert get(0x417272,30).hex() == '4a3900400414660c203c003f0000d0862880600a203c00400000d0862880'
print('PASS 2 MiB native end 5F0000 and larger-capacity full-end branch')
print('PASS both entry points, 1012 identical bytes, 12 padding differences')
for a,v in hits.items(): print(f'{a:06X} -> {v:06X}')

# Run only the unprivileged original pre-boot validator, not the privileged
# warm-start entry. All cases run in a fresh guest to avoid stale code.
driver = r"""
#include <sys/mman.h>
#include <stdio.h>
#include <stdint.h>
int main(void) {
    unsigned char *p=mmap((void*)0x400000,0x200000,PROT_READ|PROT_WRITE,
        MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if(p!=(void*)0x400000 || fread(p,1,0x200000,stdin)!=0x200000) return 2;
    int protect=getchar(), want=getchar();
    if(mprotect(p,0x200000,PROT_READ|PROT_EXEC)) return 3;
    if(protect && mprotect(p+0x1ff000,4096,PROT_NONE)) return 4;
    uint32_t (*check)(void)=(void*)0x401222;
    return (check() & 255) == want ? 0 : 5;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path/'validator.c').write_text(driver)
    subprocess.run(['m68k-linux-gnu-gcc','-static','validator.c','-o','test'],cwd=path,check=True)
    def test(label,want,guard=False):
        subprocess.run(['qemu-m68k','./test'],cwd=path,check=True,
                       input=flash+bytes([guard,want]))
        print('PASS',label,'accepted' if want else 'rejected')
    def change(a,v):
        old = int.from_bytes(get(a,4),'big')
        assert old & v == v
        struct.pack_into('>I',flash,a-base,v)
    test('original',1)
    change(0x40132a,0x44ff98)
    flash[-1024:] = b'\xff'*1024
    test('warm target alone with missing trailer',0)
    change(0x401228,0x44ffc0)
    change(0x401254,0x44ffa2)
    test('redirected validator with inaccessible trailer',1,True)
    flash[0x6000] ^= 1
    test('bad main identity with inaccessible trailer',0,True)
    # Preserve every byte of the 64-byte reply including the zero padding.
    # Only a placement example, never permission to write the SmallROM tail.
    mirror = 0x4057c0
    assert get(mirror,64)==b'\xff'*64
    flash[mirror-base:mirror-base+64]=package[-64:]
    change(0x401ba8,mirror)
    assert get(mirror,64)==package[-64:]
    print('PASS identical 64-byte query input and byte sum with mirror')

"""Check File Manager family selection and report linked sizes, without ROMs."""

from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[2]
app = root / "applets/FileManager"
nm = root / "toolchain/build/install/bin/m68k-elf-nm"
subprocess.run(["make", "-s", "-C", str(app)], check=True)
print("family applet recovery-worker flash-worker")
for hardware, stem in enumerate(("as3000/FileManager-AS3000", "neo/FileManager-Neo"), 1):
    target = app / "build" / stem
    image = target.with_suffix(".OS3KApp").read_bytes()
    worker = (target.parent / "DwnWorker.bin").read_bytes()
    flash = (target.parent / "FlashRam.bin").read_bytes()
    assert image[:4].hex() == "c0ffeead" and image[-4:].hex() == "cafefeed"
    assert int.from_bytes(image[4:8], "big") == len(image)
    assert bool(image[19] & 0x10) == (hardware == 2)
    assert int.from_bytes(image[254:256], "big") == len(worker)
    assert image[256:464] == b"\xff" * 208 and image[464:].startswith(worker)
    assert flash in image
    symbols = subprocess.check_output([nm, target.with_suffix(".elf")], text=True)
    names = {line.split()[-1] for line in symbols.splitlines() if line.strip()}
    assert ("UsbNeoStart" in names) == (hardware != 1)
    for n in (3, 5):
        for part in ("Gate", "Slot"):
            assert (part + str(n) in names) == (n == 2 * hardware + 1)
    print(target.name, len(image), len(worker), len(flash))

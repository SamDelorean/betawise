"""Build the production Dwn4 images and test reconstruction without ROMs."""

from pathlib import Path
import subprocess, sys, tempfile, struct

here = Path(__file__).resolve().parent
app = here.parents[1]
research = app.parents[1] / "research/flash-b3"
def check_worker(hardware, out):
    subprocess.run(
        [sys.executable, app / "build-dwn4.py", out, "--hardware", str(hardware)], check=True
    )
    body = (out / "DwnWorker.bin").read_bytes()
    prefix = (out / "DwnPrefix.bin").read_bytes()
    assert prefix == b"\xff" * 104 + struct.pack(">HH", 0xD404, len(body)) + b"\xff" * 208 + body
    for family, n, size in [("AS", 3, 380), ("NEO", 5, 372)]:
        gate = (out / f"Gate{family}.bin").read_bytes()
        assert len(gate) == 10 + 12 * (n - 1)
        assert len((out / f"Slot{family}.bin").read_bytes()) <= size - 8
        # Every nonzero activation value falls back without using the extension.
        for index in range(1, n):
            address = len(gate) - 12 * index
            ext = address + 8
            delta = len(gate) + index * size - ext
            assert 0 < delta < 32768 and gate[ext : ext + 4] == b"\xff" * 4
            assert gate[address:ext] == bytes.fromhex("303a000866066000")
    frames = {}
    for name in ["DwnWorker", "DwnFlash", "DwnDisplay"]:
        for line in (out / f"{name}.su").read_text().splitlines():
            loc, count, kind = line.split("\t")
            assert kind in ("static", "dynamic,bounded")
            frames[loc.split(":")[-1].split(".")[0]] = int(count)
    assert frames["Resume"] <= 192 and frames["FlashWorker"] <= 160
    assert sum(sorted(frames.values(), reverse=True)[:8]) + 64 <= 768


for hardware in (1, 2):
    with tempfile.TemporaryDirectory(prefix="dwn4-") as directory:
        check_worker(hardware, Path(directory))
subprocess.run(
    [sys.executable, research / "check-downward-search.py", "--grid", "--sample"], check=True
)

subprocess.run([sys.executable, here / "check-loader.py"], check=True)

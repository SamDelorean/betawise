"""Extra m68k Linux acceptance. Requires qemu-m68k and m68k-linux-gnu-gcc."""

from pathlib import Path
import tempfile, subprocess

here = Path(__file__).resolve().parent
app = here.parents[1]
with tempfile.TemporaryDirectory(prefix="dwn4-cuts-") as tmp:
    binary = Path(tmp) / "cuts"
    subprocess.run(
        [
            "m68k-linux-gnu-gcc",
            "-static",
            "-Os",
            "-DGRID",
            "-DSAMPLE",
            "-DFAST_CRC",
            "-I" + str(app),
            "-I" + str(app.parents[1] / "research/flash-b3"),
            here / "cuts.c",
            "-o",
            binary,
        ],
        check=True,
    )
    subprocess.run(["qemu-m68k", binary], cwd=tmp, check=True, timeout=180)

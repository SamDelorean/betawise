"""Exercise the actual ROM power calls, installer, replacement gates and warm entry."""

from pathlib import Path
import argparse
import tempfile
import struct
import run

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--model", choices=["as3000", "neo", "neo1"])
args = parser.parse_args()

with tempfile.TemporaryDirectory(prefix="fm-slots-") as tmp:
    for model, count in [("as3000", 3), ("neo", 5), ("neo1", 5)]:
        if args.model and args.model != model:
            continue
        root = Path(tmp) / model

        def trial(name, release, image=None, status=0, low=None):
            folder = root / name
            c, nor, stock = run.engine.fixture.Prepare(folder, model, "removed")
            if image is not None:
                nor.write_bytes(image)
            run.engine.Build(folder, model, run.HERE / "Driver.c", release=release)
            after = run.Execute(
                folder,
                c,
                folder / "driver.bin",
                nor,
                stock if image is None else image,
                5 if status else 0,
                status,
                low,
            )
            print("PASS", model, name, flush=True)
            return after

        trial("initial-low", 1, status=-101, low=0)
        prepared = trial("activation-low", 1, status=-101, low=1)
        end = 0x4000 if count == 3 else 0x6000
        assert prepared[end - 32 : end - 28] == b"FMBT"
        firmware = trial("retry", 1, prepared)
        entry = struct.unpack_from(">I", firmware, end - 20)[0] - 0x400000
        size = 380 if count == 3 else 372
        gate = 10 + 12 * (count - 1)
        for release in range(2, count + 1):
            before = firmware
            if release == 2:
                prepared = trial("upgrade-low", release, before, status=-101, low=1)
                assert prepared[entry : entry + gate - 4] == before[entry : entry + gate - 4]
                assert prepared[entry + gate - 2 : entry + gate] == b"\xff\xff"
                before = prepared
            firmware = trial("upgrade-%d" % release, release, before)
            offset = entry + gate + size * (release - 1)
            ext = entry + gate - 12 * (release - 1) + 8
            assert struct.unpack_from(">HH", firmware, ext) == (offset - ext, 0)
            assert struct.unpack_from(">I", firmware, offset + size - 8)[0] == release
            expected = bytearray(before)
            for a, n in [(ext, 4), (offset, size)]:
                expected[a : a + n] = firmware[a : a + n]
            assert expected == firmware
        trial("downgrade", 1, firmware, -103)
        trial("exhausted", count + 1, firmware, -104)

#!/usr/bin/env python3
"""Independent export/unpack round trips and invalid envelopes."""

from pathlib import Path
import importlib.util
import struct
import sys
import zlib

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
sys.path.insert(0, str(APP / "tests"))
from ArchiveFixtures import Record

spec = importlib.util.spec_from_file_location("unpack", APP / "tools/unpack-archive.py")
unpack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(unpack)
for layout in [0, 1]:
    for codec in [0, 1]:
        for n in [127, 4097, 131072] if codec else [0, 1, 19, 20, 21, 127, 4097, 131072]:
            data = b"A" * n if codec else bytes(i % 256 for i in range(n))
            blob = Record(27, "Native.txt", data, codec=codec, layout=layout, password=b"pass")
            recovered, metadata = unpack.Decode(blob)
            assert (
                recovered == data
                and metadata["name"] == "Native.txt"
                and metadata["password"] == "pass"
                and metadata["serial"] == 27
            )
            for offset in [0, 4, 16, 24, 28, 31, 36, 48, 52, 80, 92, 108, 132, len(blob) - 1]:
                broken = bytearray(blob)
                broken[offset] ^= 1
                try:
                    unpack.Decode(broken)
                except ValueError:
                    pass
                else:
                    assert False, offset
            if n > 20:
                broken = bytearray(blob)
                broken[136] ^= 1
                try:
                    unpack.Decode(broken)
                except ValueError:
                    pass
                else:
                    assert False, "payload corruption"
print(
    "PASS standalone unpack: both codecs/layouts, native metadata, edge sizes and corrupted envelopes"
)

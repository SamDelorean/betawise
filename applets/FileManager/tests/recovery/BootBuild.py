"""Configure the immutable template in known disposable SmallROM tails."""

from pathlib import Path
import importlib.util
import struct
import zlib

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]


def Build(out, model):
    spec = importlib.util.spec_from_file_location("bootstrap_builder", APP / "build-bootstrap.py")
    builder = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(builder)
    binary, symbols = builder.Build(out / "bootstrap")
    blob = bytearray(binary.read_bytes())
    neo = model == "neo"
    begin, hook = (0x405A96, 0x405F98) if neo else (0x403A96, 0x403F98)
    values = [
        0x464D4230,
        0,
        0x46FF98 if neo else 0x4FFF98,
        0x7D0000 if neo else 0x460000,
        0x7E0000 if neo else 0x480000,
        0x10000 if neo else 0x20000,
        0x7E000 if neo else 0x3E000,
        0x80000 if neo else 0x40000,
        (0x80000 if neo else 0x40000) - 0x2800 + 0x290,
        0x800000 if neo else 0x500000,
    ]
    config = struct.pack(">10I", *values)
    config += struct.pack(">I", zlib.crc32(config))
    offset = symbols["RecoveryBootstrapConfiguration"]
    blob[offset : offset + len(config)] = config
    assert len(blob) <= hook - begin + 104 and blob[0x502:0x508] == b"\xff" * 6
    (out / "Failed.txt").write_text(str(begin + symbols["RecoveryBootstrapFailed"]))
    return begin, hook, blob

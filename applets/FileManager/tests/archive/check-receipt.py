#!/usr/bin/env python3
"""Independent receipt wire fixtures and every interrupted publication byte."""

from pathlib import Path
import ctypes as C
import struct
import subprocess
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]


class Receipt(C.Structure):
    _fields_ = [
        (x, C.c_uint32)
        for x in ["generation", "address", "bytes", "headerCRC", "payloadCRC", "kindOwner"]
    ]


with tempfile.TemporaryDirectory(prefix="fm-receipt-") as temporary:
    out = Path(temporary)
    (out / "Stub.c").write_text(
        "#include <stdint.h>\nuint8_t Memory[0x800000];\nuint8_t UsbFilesMemoryByte(uint32_t a){return Memory[a];}\n"
    )
    so = out / "receipt.so"
    subprocess.run(
        [
            "cc",
            "-shared",
            "-fPIC",
            "-std=c99",
            "-O2",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I" + str(APP),
            *[str(APP / x) for x in ["ArchiveReceipt.c", "ArchiveRecord.c", "ArchiveCodec.c"]],
            str(out / "Stub.c"),
            "-o",
            str(so),
        ],
        check=True,
    )
    lib = C.CDLL(str(so))
    memory = (C.c_uint8 * 0x800000).in_dll(lib, "Memory")
    lib.ArchiveReceiptRead.argtypes = [
        C.c_uint32,
        C.c_uint32,
        C.c_uint32,
        C.c_uint32,
        C.POINTER(Receipt),
    ]
    lib.ArchiveReceiptRead.restype = C.c_bool
    record = Receipt(19, 0x480000, 0x10000, 0x12345678, 0x87654321, 0xF100A1F1)
    wire = (C.c_uint8 * 32)()
    lib.ArchiveReceiptBuild(wire, C.byref(record))
    expected = struct.pack(">7I", 0x46525031, *[getattr(record, x) for x, _ in Receipt._fields_])
    expected += struct.pack(">I", zlib.crc32(expected))
    assert bytes(wire) == expected
    a = 0x7DE000

    def Read():
        return lib.ArchiveReceiptRead(a, 19, 0x470000, 0x7D0000, C.byref(Receipt()))

    # Writer emits body/checksum, then the signature. No incomplete byte
    # prefix may authorize erasing a partially received record.
    order = list(range(4, 32)) + list(range(4))
    for cut in range(33):
        memory[a : a + 32] = b"\xff" * 32
        for i in order[:cut]:
            memory[a + i] = expected[i]
        assert Read() == (cut == 32), cut
    for bit in range(256):
        memory[a : a + 32] = expected
        memory[a + bit // 8] ^= 1 << (bit % 8)
        assert not Read(), bit
    for field, value in [
        ("generation", 18),
        ("address", 0x480001),
        ("address", 0x460000),
        ("bytes", 139),
        ("bytes", 0x400000),
        ("kindOwner", 0xF101A1F1),
    ]:
        changed = Receipt(*[getattr(record, x) for x, _ in Receipt._fields_])
        setattr(changed, field, value)
        lib.ArchiveReceiptBuild(wire, C.byref(changed))
        memory[a : a + 32] = bytes(wire)
        assert not Read(), (field, value)
print(
    "PASS append receipts: independent CRC/wire, every-byte interruption, all single-bit corruptions and extent/kind/epoch bounds"
)

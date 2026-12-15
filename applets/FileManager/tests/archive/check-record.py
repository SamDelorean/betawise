#!/usr/bin/env python3
"""Independent version-zero wire/CRC/bounds fixtures, without firmware."""

from pathlib import Path
import ctypes as C
import struct
import subprocess
import tempfile
import zlib

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]


class Native(C.Structure):
    _fields_ = [
        (x, C.c_uint32) for x in ["length", "saved", "capacity", "reserved", "position"]
    ] + [
        ("password", C.c_char * 7),
        ("opaque", C.c_uint8),
        ("flags", C.c_uint32),
        ("name", C.c_char * 16),
        ("id", C.c_uint16),
        ("tag", C.c_uint16),
    ]


class Record(C.Structure):
    _fields_ = (
        [
            (x, C.c_uint32)
            for x in ["address", "size", "stored", "extent", "checksum", "storedChecksum", "serial"]
        ]
        + [("owner", C.c_uint16)]
        + [(x, C.c_uint8) for x in ["group", "codec", "layout", "state"]]
        + [("native", Native)]
    )


assert C.sizeof(Native) == 52
with tempfile.TemporaryDirectory(prefix="fm-record-") as temporary:
    out = Path(temporary)
    (out / "Stub.c").write_text(
        "#include <stdint.h>\nuint8_t Memory[0x800000];\nuint8_t UsbFilesMemoryByte(uint32_t a){return Memory[a];}\n"
    )
    so = out / "record.so"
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
            str(APP / "ArchiveRecord.c"),
            str(APP / "ArchiveCodec.c"),
            str(out / "Stub.c"),
            "-o",
            str(so),
        ],
        check=True,
    )
    lib = C.CDLL(str(so))
    memory = (C.c_uint8 * 0x800000).in_dll(lib, "Memory")
    lib.ArchiveRecordBuild.argtypes = [C.c_void_p, C.POINTER(Record), C.c_void_p]
    lib.ArchiveRecordBuild.restype = C.c_bool
    lib.ArchiveRecordRead.argtypes = [C.c_uint32, C.c_uint32, C.POINTER(Record)]
    lib.ArchiveRecordVerify.argtypes = [C.POINTER(Record)]
    lib.ArchiveRecordVerify.restype = C.c_bool
    lib.ArchiveRecordBytes.argtypes = [C.POINTER(Record), C.c_uint32, C.c_void_p, C.c_uint32]
    lib.ArchiveRecordBytes.restype = C.c_bool
    address = 0x480000

    def HeaderCRC(h):
        return zlib.crc32(h[:31] + h[32:48] + h[52:])

    def Build(n, layout=0):
        data = bytes((i * 13 + 7) & 255 for i in range(n))
        r = Record(
            address,
            (136 + n + 5) & ~1,
            n,
            n,
            zlib.crc32(data),
            zlib.crc32(data),
            0x12345678,
            0xA123,
            3,
            0,
            0,
            255,
        )
        r.layout = layout
        prefix = min(n, 20) if layout else 0
        r.size = (136 + n - prefix + 5) & ~1
        r.native = Native(
            n // 2,
            n,
            n + 512,
            512 if n else 0,
            n // 3,
            b"secret",
            0x5A,
            0x12345604,
            b"Example name.md",
            0x0301,
            0xFF,
        )
        inline = (C.c_uint8 * max(1, prefix)).from_buffer_copy(data[:prefix] or b"\0")
        h = (C.c_uint8 * 136)()
        assert lib.ArchiveRecordBuild(h, C.byref(r), inline)
        header = bytes(h)
        assert struct.unpack_from(">6I", header) == (
            0xC0FFEEAD,
            r.size,
            0,
            0,
            0xFE000000,
            0xF1000000,
        )
        assert header[24:36] == bytes.fromhex("464d41300000") + bytes([layout]) + bytes.fromhex(
            "ffa1230300"
        )
        assert struct.unpack_from(">4I", header, 36) == (n, n, zlib.crc32(data), HeaderCRC(header))
        assert header[0x50:0x58] == b"secret\0\x5a" and header[0x5C:0x6C] == b"Example name.md\0"
        assert (
            header[0x70:0x84] == data[:prefix] + b"\xff" * (20 - prefix)
            and header[0x84:] == b"\0\0\0\x88"
        )
        image = (
            header
            + data[prefix:]
            + b"\xff" * (r.size - 140 - n + prefix)
            + bytes.fromhex("cafefeed")
        )
        memory[address : address + len(image)] = image
        return r, image

    for layout in [0, 1]:
        for n in [0, 1, 2, 19, 20, 21, 255, 512, 65537, 131072, 426496]:
            r, image = Build(n, layout)
            parsed = Record()
            assert lib.ArchiveRecordRead(address, address + r.size, C.byref(parsed)) == 0
            assert (
                parsed.native.saved == n
                and parsed.native.capacity == n + 512
                and parsed.native.opaque == 0x5A
            )
            assert lib.ArchiveRecordVerify(C.byref(parsed))
            data = (C.c_uint8 * max(1, n))()
            assert lib.ArchiveRecordBytes(C.byref(parsed), 0, data, n) and bytes(data)[:n] == bytes(
                (i * 13 + 7) & 255 for i in range(n)
            )
            for offset in sorted(set([0, 1, 18, 19, 20, 21, max(0, n - 1), n])):
                if offset > n:
                    continue
                count = min(37, n - offset)
                chunk = (C.c_uint8 * max(1, count))()
                assert lib.ArchiveRecordBytes(C.byref(parsed), offset, chunk, count)
                assert bytes(chunk)[:count] == bytes(
                    (i * 13 + 7) & 255 for i in range(offset, offset + count)
                )
            assert not lib.ArchiveRecordBytes(C.byref(parsed), n, data, 1)
            assert lib.ArchiveRecordRead(address, address + r.size - 1, C.byref(Record())) != 0
            memory[address + 31] = 127
            assert (
                lib.ArchiveRecordRead(address, address + r.size, C.byref(parsed)) == 0
                and parsed.state == 127
                and lib.ArchiveRecordVerify(C.byref(parsed))
            )
            memory[address : address + len(image)] = image
            if n:
                payload = address + (0x70 if layout else 136)
                memory[payload] ^= 1
                assert not lib.ArchiveRecordVerify(C.byref(r))
                memory[payload] ^= 1
            for p in [
                0,
                4,
                8,
                12,
                16,
                20,
                22,
                24,
                28,
                29,
                30,
                35,
                36,
                40,
                44,
                48,
                52,
                56,
                60,
                64,
                80,
                87,
                92,
                108,
                112,
                132,
                r.size - 1,
            ]:
                memory[address + p] ^= 1
                assert lib.ArchiveRecordRead(address, address + r.size, C.byref(Record())) != 0, (
                    n,
                    p,
                )
                memory[address + p] ^= 1
            # Signature publication is the last operation. Every incomplete prefix
            # remains outside the native/our record chain; source data stays intact.
            for prefix in range(4):
                memory[address : address + 4] = image[:prefix] + b"\xff" * (4 - prefix)
                assert lib.ArchiveRecordRead(address, address + r.size, C.byref(Record())) == -32
            memory[address : address + 4] = image[:4]
    r, image = Build(1024)
    for field, value in [
        ("layout", 2),
        ("codec", 2),
        ("state", 0),
        ("size", 140),
        ("extent", 1023),
        ("address", 0x480001),
    ]:
        old = getattr(r, field)
        setattr(r, field, value)
        assert not lib.ArchiveRecordBuild((C.c_uint8 * 136)(), C.byref(r), None)
        setattr(r, field, old)
    print(
        "PASS raw archive wire, native semantic metadata, CRCs, odd/empty/large extents, deletion, bounds and torn publication"
    )

#!/usr/bin/env python3
"""Independent JEDEC/CFI geometry fixtures; never issues real commands."""

from pathlib import Path
import ctypes as C
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]


class Region(C.Structure):
    _fields_ = [(x, C.c_uint32) for x in ["offset", "count", "size"]]


class Device(C.Structure):
    _fields_ = (
        [
            (x, C.c_uint32)
            for x in ["base", "capacity", "ownedBegin", "ownedEnd", "ramEnd", "unlock1", "unlock2"]
        ]
        + [("commandMask", C.c_uint16)]
        + [(x, C.c_uint8) for x in ["family", "width", "regionCount", "reserved"]]
        + [("regions", Region * 4)]
    )


class Identity(C.Structure):
    _fields_ = [
        ("device", Device),
        ("manufacturer", C.c_uint16),
        ("part", C.c_uint16),
        ("queried", C.c_uint8),
        ("queryShift", C.c_uint8),
    ]


with tempfile.TemporaryDirectory(prefix="fm-catalog-") as temporary:
    out = Path(temporary)
    (out / "Stub.c").write_text(
        '#include "FlashEngine.h"\nint32_t FlashEngineHostRun(FlashCommand* c) {(void)c;return -3;}\n'
    )
    lib = out / "catalog.so"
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
            "-DFLASH_ENGINE_HOST",
            "-I" + str(APP),
            str(APP / "FlashCatalog.c"),
            str(APP / "FlashEngine.c"),
            str(out / "Stub.c"),
            "-o",
            str(lib),
        ],
        check=True,
    )
    code = C.CDLL(str(lib))
    code.FlashCatalogLegacy.argtypes = [
        C.c_uint16,
        C.c_uint16,
        C.c_uint8,
        C.c_uint8,
        C.c_uint32,
        C.POINTER(Identity),
    ]
    code.FlashCatalogCFI.argtypes = [
        C.c_void_p,
        C.c_uint16,
        C.c_uint8,
        C.c_uint8,
        C.c_uint16,
        C.c_uint32,
        C.POINTER(Identity),
    ]
    A = [16384, 8192, 8192, 32768] + [65536] * 7
    B = [16384, 8192, 8192, 32768] + [65536] * 15
    D = [8192] * 8 + [65536] * 15
    old = [16384, 8192, 8192, 98304] + [131072] * 7

    def Sizes(identity):
        d = identity.device
        result = []
        cursor = 0
        for r in list(d.regions)[: d.regionCount]:
            assert r.offset == cursor
            result += [r.size] * r.count
            cursor += r.size * r.count
        assert cursor == d.capacity
        assert d.ownedBegin == d.ownedEnd == 0x400000, "query accidentally grants writes"
        return result

    cases = []
    for vendor in [1, 0x20, 4]:
        cases += [
            (vendor, 0xEB if vendor == 0x20 else 0xB6, 1, A),
            (vendor, 0xDC if vendor == 0x20 else 0x37, 1, B),
            (vendor, 0x5B, 1, B),
            (vendor, 0x225B, 2, B),
        ]
    cases += [
        (0x89, 0x99, 1, old),
        (0x89, 0x9D, 1, old),
        (0x89, 0x889D, 2, old),
        (0x89, 0xD3, 1, D),
        (0x89, 0xD2, 1, D[::-1]),
        (0x89, 0x8893, 2, D),
        (0x89, 0x8892, 2, D[::-1]),
        (1, 0x2249, 2, [16384, 8192, 8192, 32768] + [65536] * 31),
        (0x20, 0x2257, 2, [8192] * 8 + [65536] * 63),
        (0x20, 0x2256, 2, [65536] * 63 + [8192] * 8),
    ]
    for vendor, part, width, sizes in cases:
        result = Identity()
        assert code.FlashCatalogLegacy(vendor, part, width, 0, 0x80000, C.byref(result)) == 0
        assert Sizes(result) == sizes, (vendor, part)
    assert code.FlashCatalogLegacy(0x89, 0x99, 2, 0, 0x80000, C.byref(Identity())) != 0

    def Table(top=2, pair=False, command=2, regions=None):
        q = bytearray(512)

        def Byte(index, value):
            q[index * 2] = value if pair else 0
            q[index * 2 + 1] = value

        def LE(index, value):
            Byte(index, value & 255)
            Byte(index + 1, value >> 8)

        for i, b in enumerate(b"QRY"):
            Byte(0x10 + i, b)
        LE(0x13, command)
        LE(0x15, 0x40)
        Byte(0x27, 21 if pair else 22)
        LE(0x28, 0 if pair else 2)
        regions = regions or [(8, 8192), (31 if pair else 63, 65536)]
        Byte(0x2C, len(regions))
        for i, (count, size) in enumerate(regions):
            LE(0x2D + i * 4, count - 1)
            LE(0x2F + i * 4, size // 256)
        for i, b in enumerate(b"PRI13"):
            Byte(0x40 + i, b)
        Byte(0x4F, top)
        return q

    def Decode(q, lanes=255):
        array = (C.c_uint8 * len(q)).from_buffer_copy(q)
        result = Identity()
        status = code.FlashCatalogCFI(array, 256, 2, 1, lanes, 0x80000, C.byref(result))
        return status, result

    for top in [2, 3]:
        status, result = Decode(Table(top))
        assert status == 0
        sizes = [8192] * 8 + [65536] * 63
        assert Sizes(result) == (sizes if top == 2 else sizes[::-1])
    status, result = Decode(Table(pair=True), 65535)
    assert status == 0 and Sizes(result) == [16384] * 8 + [131072] * 31
    status, result = Decode(Table(command=1, regions=[(64, 65536)]))
    assert status == 0 and Sizes(result) == [65536] * 64
    for address, value in [
        (0x10, 0),
        (0x13, 0xFF),
        (0x27, 23),
        (0x28, 3),
        (0x2C, 0),
        (0x2C, 5),
        (0x2D, 6),
        (0x2F, 0),
        (0x4F, 0),
        (0x40, 0),
    ]:
        q = Table()
        q[address * 2 + 1] = value
        assert Decode(q)[0] != 0, (address, value)
    q = Table(pair=True)
    q[0x2D * 2] ^= 1
    assert Decode(q, 65535)[0] != 0
    print(
        "PASS",
        len(cases),
        "legacy maps; CFI top/bottom, paired lanes, uniform Intel, malformed/ambiguous rejection",
    )

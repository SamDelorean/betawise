#!/usr/bin/env python3
"""Independent zlib round trips, streaming bounds and malformed inputs."""

from pathlib import Path
import ctypes as C
import random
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
            for x in [
                "address",
                "size",
                "stored",
                "extent",
                "checksum",
                "storedChecksum",
                "serial",
            ]
        ]
        + [("owner", C.c_uint16)]
        + [(x, C.c_uint8) for x in ["group", "codec", "state"]]
        + [("native", Native)]
    )


class Encoding(C.Structure):
    _fields_ = [(x, C.c_uint32) for x in ["stored", "checksum", "storedChecksum"]] + [
        ("codes", C.c_uint16 * 286),
        ("lengths", C.c_uint8 * 286),
        ("codec", C.c_uint8),
    ]


with tempfile.TemporaryDirectory(prefix="fm-codec-") as temporary:
    out = Path(temporary)
    stub = out / "Stub.c"
    stub.write_text("""#include "ArchiveCodec.h"
uint8_t Memory[0x800000];
uint8_t UsbFilesMemoryByte(uint32_t a){return Memory[a];}
int Decode(uint32_t a,uint32_t end,uint8_t* out,uint32_t length){
 ArchiveRecord r;
 return !ArchiveRecordRead(a,end,&r) && r.extent==length && ArchiveDecode(&r,out,0,0);
}
""")
    so = out / "codec.so"
    subprocess.run(
        [
            "cc",
            "-shared",
            "-fPIC",
            "-O2",
            "-std=c99",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I" + str(APP),
            str(APP / "ArchiveRecord.c"),
            str(APP / "ArchiveCodec.c"),
            str(APP / "ArchiveInflate.c"),
            str(stub),
            "-o",
            str(so),
        ],
        check=True,
    )
    lib = C.CDLL(str(so))
    memory = (C.c_uint8 * 0x800000).in_dll(lib, "Memory")
    source, address = 0x8000, 0x480000
    import gzip

    decode = lib.ArchiveGzipDecode
    decode.restype = C.c_bool

    def check_gzip(data, plain):
        memory[address : address + len(data)] = data
        size = C.c_uint32()
        out = C.create_string_buffer(len(plain) + 1)
        for dst in (None, out):
            assert decode(address, len(data), dst, len(plain), C.byref(size))
            assert size.value == len(plain)
        assert out.raw == plain + b"\0"
        if plain:
            assert not decode(address, len(data), out, len(plain) - 1, C.byref(size))
        assert not decode(address, len(data) - 1, out, len(plain), C.byref(size))
        for off in (4, 8):
            memory[address + len(data) - off] ^= 1
            assert not decode(address, len(data), out, len(plain), C.byref(size))
            memory[address + len(data) - off] ^= 1

    plain = random.Random(2).randbytes(18000) * 2
    for level in [0, 1, 9]:
        check_gzip(
            gzip.compress(plain, level) + gzip.compress(b"tail"), plain + b"tail"
        )
    head = b"\x1f\x8b\x08\x1e" + bytes(6) + b"\x03\0abcname\0comment\0"
    check_gzip(
        head + zlib.crc32(head).to_bytes(4, "little")[:2] + gzip.compress(b"x")[10:],
        b"x",
    )
    print(
        "PASS gzip members, optional headers, long distances, truncation, bounds and CRC"
    )
    lib.ArchiveCodecPrepare.argtypes = [C.c_uint32, C.c_uint32, C.POINTER(Encoding)]
    lib.ArchiveCodecPrepare.restype = C.c_bool
    Sink = C.CFUNCTYPE(C.c_bool, C.c_void_p, C.c_uint8)
    lib.ArchiveCodecEmit.argtypes = [
        C.c_uint32,
        C.c_uint32,
        C.POINTER(Encoding),
        Sink,
        C.c_void_p,
    ]
    lib.ArchiveCodecEmit.restype = C.c_bool
    lib.ArchiveRecordBuild.argtypes = [C.c_void_p, C.POINTER(Record)]
    lib.ArchiveRecordBuild.restype = C.c_bool
    lib.ArchiveRecordVerify.argtypes = [C.POINTER(Record)]
    lib.ArchiveRecordVerify.restype = C.c_bool
    lib.Decode.argtypes = [C.c_uint32, C.c_uint32, C.c_void_p, C.c_uint32]

    def Install(data, codec, stream):
        size = (136 + len(stream) + 5) & ~1
        r = Record(
            address,
            size,
            len(stream),
            len(data),
            zlib.crc32(data),
            zlib.crc32(stream),
            1,
            0xA123,
            0,
            codec,
            255,
        )
        r.native = Native(
            len(data), len(data), len(data) + 512, 512, 0, b"", 0, 0, b"Codec", 1, 255
        )
        h = (C.c_uint8 * 136)()
        assert lib.ArchiveRecordBuild(h, C.byref(r))
        image = (
            bytes(h)
            + stream
            + b"\xff" * (size - 140 - len(stream))
            + bytes.fromhex("cafefeed")
        )
        memory[address : address + size] = image
        return r

    rng = random.Random(73001)
    fib = [1, 1]
    for _ in range(21):
        fib.append(sum(fib[-2:]))
    corpus = [
        b"",
        b"A",
        b"A" * 20,
        b"A" * 21,
        b"A" * 513,
        b"A" * 131072,
        bytes(range(256)) * 256,
        bytes(rng.randrange(256) for _ in range(32769)),
        b"\xa7" * 65537,
        b"The file manager keeps each verified backup and preserves its native metadata.\r"
        * 1200,
        (APP / "README.md").read_bytes(),
        b"".join(bytes([i]) * n for i, n in enumerate(fib)),
    ]
    corpus.extend(b"A" * n for n in range(30, 67))
    for number, data in enumerate(corpus):
        memory[source : source + len(data)] = data
        e = Encoding()
        assert lib.ArchiveCodecPrepare(source, len(data), C.byref(e))
        emitted = bytearray()
        callback = Sink(lambda _, byte: emitted.append(byte) is None)
        assert lib.ArchiveCodecEmit(source, len(data), C.byref(e), callback, None)
        codec, reference = e.codec, bytes(emitted)
        if codec:
            decoder = zlib.decompressobj(-15)
            assert (
                decoder.decompress(reference) == data
                and decoder.eof
                and not decoder.unused_data
            )
            assert len(reference) < len(data)
        else:
            assert reference == data
        if number == 5:
            assert codec and len(reference) < 1024
        if number == 7:
            assert not codec
        assert (
            e.stored == len(reference)
            and e.checksum == zlib.crc32(data)
            and e.storedChecksum == zlib.crc32(reference)
        )
        stop = Sink(lambda _, byte: False)
        if data:
            assert not lib.ArchiveCodecEmit(source, len(data), C.byref(e), stop, None)
        r = Install(data, codec, reference)
        decoded = (C.c_uint8 * max(1, len(data)))()
        assert lib.ArchiveRecordVerify(C.byref(r)) and lib.Decode(
            address, address + r.size, decoded, len(data)
        )
        assert bytes(decoded)[: len(data)] == data
        print(
            "PASS codec", number, "raw", len(data), "stored", e.stored, "kind", e.codec
        )
    data = b"A" * 513
    stream = zlib.compress(data, wbits=-15)
    for bad in [
        stream[:-1],
        stream + b"!",
        b"\x07\0",
        b"\x03\x02\0",
        b"\x05\0\0\0",
        b"\xfd\xff\xff\xff",
    ]:
        r = Install(data, 1, bad)
        assert not lib.ArchiveRecordVerify(C.byref(r))
    # External DEFLATE can look farther back than a native backup allows.
    data = rng.randbytes(2048) * 4
    r = Install(data, 1, zlib.compress(data, wbits=-15))
    assert not lib.ArchiveRecordVerify(C.byref(r))
    assert not lib.ArchiveCodecPrepare(source, 0x80001, C.byref(Encoding()))
    assert not lib.ArchiveCodecPrepare(0x7FFFF, 2, C.byref(Encoding()))
    print(
        "PASS DEFLATE, native window bounds, malformed streams, sink failures and raw fallback"
    )

#!/usr/bin/env python3
"""Independent canonical Huffman goldens, streaming bounds and malformed inputs."""

from pathlib import Path
import ctypes as C
import heapq
import random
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


class Encoding(C.Structure):
    _fields_ = [(x, C.c_uint32) for x in ["stored", "checksum", "storedChecksum"]] + [
        ("codes", C.c_uint16 * 256),
        ("lengths", C.c_uint8 * 256),
        ("prefix", C.c_uint8 * 20),
        ("codec", C.c_uint8),
    ]


def Reference(data):
    weights = [data.count(i) for i in range(256)]
    heap = [(w, i) for i, w in enumerate(weights) if w]
    heapq.heapify(heap)
    parent = {}
    lengths = [0] * 256
    node = 256
    if not heap:
        return 0, data
    if len(heap) == 1:
        lengths[heap[0][1]] = 1
    else:
        while len(heap) > 1:
            a, x = heapq.heappop(heap)
            b, y = heapq.heappop(heap)
            parent[x] = parent[y] = node
            heapq.heappush(heap, (a + b, node))
            node += 1
        for i, w in enumerate(weights):
            if w:
                j = i
                while j in parent:
                    lengths[i] += 1
                    j = parent[j]
    if max(lengths) > 15:
        return 0, data
    counts = [lengths.count(w) if w else 0 for w in range(16)]
    codes = {}
    code = 0
    for w in range(1, 16):
        code = (code + counts[w - 1]) * 2
        for symbol in range(256):
            if lengths[symbol] == w:
                codes[symbol] = (code, w)
                code += 1
        # The recurrence needs the FIRST code of this width.
        code -= counts[w]
    dictionary = struct.pack(">16H", *counts) + bytes(
        s for w in range(1, 16) for s in range(256) if lengths[s] == w
    )
    bits = "".join(f"{codes[b][0]:0{codes[b][1]}b}" for b in data)
    stream = dictionary + bytes(
        int(bits[i : i + 8].ljust(8, "0"), 2) for i in range(0, len(bits), 8)
    )
    physical = lambda n: (136 + max(n - 20, 0) + 5) & ~1
    return (1, stream) if physical(len(stream)) < physical(len(data)) else (0, data)


with tempfile.TemporaryDirectory(prefix="fm-codec-") as temporary:
    out = Path(temporary)
    stub = out / "Stub.c"
    stub.write_text("""#include "ArchiveCodec.h"
uint8_t Memory[0x800000];
uint8_t UsbFilesMemoryByte(uint32_t a){return Memory[a];}
int Decode(uint32_t a,uint32_t end,uint8_t* out,uint32_t length){
 ArchiveRecord r;ArchiveDecoder d;if(ArchiveRecordRead(a,end,&r)||r.extent!=length||!ArchiveDecodeBegin(&d,&r))return 0;
 uint32_t p=0;while(p<length){uint32_t n=1+(p%257);if(n>length-p)n=length-p;if(!ArchiveDecodeRead(&d,out+p,n))return 0;p+=n;}
 return !ArchiveDecodeRead(&d,out,1);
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
            str(stub),
            "-o",
            str(so),
        ],
        check=True,
    )
    lib = C.CDLL(str(so))
    memory = (C.c_uint8 * 0x800000).in_dll(lib, "Memory")
    source, address = 0x8000, 0x480000
    lib.ArchiveCodecPrepare.argtypes = [C.c_uint32, C.c_uint32, C.POINTER(Encoding)]
    lib.ArchiveCodecPrepare.restype = C.c_bool
    Sink = C.CFUNCTYPE(C.c_bool, C.c_void_p, C.c_uint8)
    lib.ArchiveCodecEmit.argtypes = [C.c_uint32, C.c_uint32, C.POINTER(Encoding), Sink, C.c_void_p]
    lib.ArchiveCodecEmit.restype = C.c_bool
    lib.ArchiveRecordBuild.argtypes = [C.c_void_p, C.POINTER(Record), C.c_void_p]
    lib.ArchiveRecordBuild.restype = C.c_bool
    lib.ArchiveRecordVerify.argtypes = [C.POINTER(Record)]
    lib.ArchiveRecordVerify.restype = C.c_bool
    lib.Decode.argtypes = [C.c_uint32, C.c_uint32, C.c_void_p, C.c_uint32]

    def Install(data, codec, stream, layout=1):
        prefix = min(20, len(stream)) if layout else 0
        size = (136 + len(stream) - prefix + 5) & ~1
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
            layout,
            255,
        )
        r.native = Native(
            len(data), len(data), len(data) + 512, 512, 0, b"", 0, 0, b"Codec", 1, 255
        )
        h = (C.c_uint8 * 136)()
        inline = (C.c_uint8 * max(1, prefix)).from_buffer_copy(stream[:prefix] or b"\0")
        assert lib.ArchiveRecordBuild(h, C.byref(r), inline)
        image = (
            bytes(h)
            + stream[prefix:]
            + b"\xff" * (size - 140 - len(stream) + prefix)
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
        b"The file manager keeps each verified backup and preserves its native metadata.\r" * 1200,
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
        codec, reference = Reference(data)
        assert e.codec == codec and bytes(emitted) == reference, (number, e.codec, codec)
        assert (
            e.stored == len(reference)
            and e.checksum == zlib.crc32(data)
            and e.storedChecksum == zlib.crc32(reference)
        )
        assert bytes(e.prefix)[: min(20, len(reference))] == reference[:20]
        stop = Sink(lambda _, byte: False)
        if data:
            assert not lib.ArchiveCodecEmit(source, len(data), C.byref(e), stop, None)
        for layout in [0, 1]:
            r = Install(data, codec, reference, layout)
            decoded = (C.c_uint8 * max(1, len(data)))()
            assert lib.ArchiveRecordVerify(C.byref(r)) and lib.Decode(
                address, address + r.size, decoded, len(data)
            )
            assert bytes(decoded)[: len(data)] == data
        print("PASS codec", number, "raw", len(data), "stored", e.stored, "kind", e.codec)
    data = b"A" * 513
    _, stream = Reference(data)
    bad = []
    x = bytearray(stream)
    x[3] = 3
    bad.append(bytes(x))  # oversubscribed dictionary
    x = bytearray(stream)
    x[3] = 0
    x[5] = 1
    bad.append(bytes(x))  # incomplete tree
    x = bytearray(stream)
    x[-1] |= 1
    bad.append(bytes(x))  # nonzero padding
    bad.extend([stream[:-1], stream + b"\0"])
    data2 = b"AB" * 512
    _, two = Reference(data2)
    x = bytearray(two)
    x[33] = x[32]
    r = Install(data2, 1, bytes(x))
    assert not lib.ArchiveRecordVerify(C.byref(r))
    for stream in bad:
        r = Install(data, 1, stream)
        assert not lib.ArchiveRecordVerify(C.byref(r))
    assert not lib.ArchiveCodecPrepare(source, 0x80001, C.byref(Encoding()))
    assert not lib.ArchiveCodecPrepare(0x7FFFF, 2, C.byref(Encoding()))
    print(
        "PASS canonical dictionaries, padding, truncation, trailing bytes, duplicate symbols, streaming bounds and raw fallback"
    )

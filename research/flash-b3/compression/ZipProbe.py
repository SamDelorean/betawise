"""Host oracle for an on-demand ZIP. No compression, seek or entry table in the emitter."""

import gzip
import io
import struct
import zipfile
import zlib


def stored(data):
    for offset in range(0, max(1, len(data)), 65535):
        piece = data[offset : offset + 65535]
        n = len(piece)
        yield struct.pack("<BHH", offset + n == len(data), n, n ^ 65535)
        yield piece


def emit(records):
    # records() replays the visible archive list in the same order. Metadata
    # includes the CRC and sizes so the first pass never has to seek back.
    offset = 0
    for name, method, crc, length, payload in records():
        yield struct.pack(
            "<I5H3I2H",
            0x04034B50,
            20,
            0,
            method,
            0,
            33,
            crc,
            len(payload),
            length,
            len(name),
            0,
        )
        yield name
        yield payload
        offset += 30 + len(name) + len(payload)
    start = offset
    offset = count = size = 0
    for name, method, crc, length, payload in records():
        yield struct.pack(
            "<I6H3I5H2I",
            0x02014B50,
            20,
            20,
            0,
            method,
            0,
            33,
            crc,
            len(payload),
            length,
            len(name),
            0,
            0,
            0,
            0,
            0,
            offset,
        )
        yield name
        count += 1
        size += 46 + len(name)
        offset += 30 + len(name) + len(payload)
    yield struct.pack("<I4H2IH", 0x06054B50, 0, 0, count, count, size, start, 0)


def verify(samples, results):
    def records():
        for key, data in samples.items():
            mode, payload = results[key]
            yield (
                (key + ".raw").encode("ascii"),
                8 if mode else 0,
                zlib.crc32(data),
                len(data),
                payload,
            )

    # Only the host verifier buffers a whole ZIP.
    image = b"".join(emit(records))
    assert len(image) == 22 + sum(
        76 + 2 * len(name) + len(p) for name, _, _, _, p in records()
    )
    with zipfile.ZipFile(io.BytesIO(image)) as z:
        assert len(z.infolist()) == len(samples)
        for key, data in samples.items():
            assert z.read(key + ".raw") == data
    for n in (0, 1, 65534, 65535, 65536, 131070, 131071):
        data = (bytes(range(256)) * 513)[:n]
        body = b"".join(stored(data))
        member = (
            bytes.fromhex("1f8b08000000000000ff")
            + body
            + struct.pack("<II", zlib.crc32(data), n)
        )
        assert gzip.decompress(member) == data
        assert len(member) == n + 18 + 5 * max(1, (n + 65534) // 65535)
    print("PASS ZIP payload reuse and stored-block gzip boundaries", flush=True)


if __name__ == "__main__":
    samples = {"empty": b"", "raw": bytes(range(256)), "text": b"AlphaSmart " * 500}
    results = {}
    for name, data in samples.items():
        compressor = zlib.compressobj(wbits=-15)
        encoded = compressor.compress(data) + compressor.flush()
        results[name] = (1, encoded) if len(encoded) < len(data) else (0, data)
    verify(samples, results)

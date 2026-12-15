#!/usr/bin/env python3
"""Validate a FileManager .fma backup and recover native bytes plus metadata.

Uses Python's standard library. The .raw output is the native file image, not
an AlphaWord/BetaWriter text conversion. Keep the JSON for future restoration.
"""

import argparse
import json
from pathlib import Path
import struct
import zlib


def Decode(blob):
    def U32(offset):
        return struct.unpack_from(">I", blob, offset)[0]

    if (
        len(blob) < 140
        or U32(0) != 0xC0FFEEAD
        or U32(4) != len(blob)
        or len(blob) & 1
        or blob[-4:] != bytes.fromhex("cafefeed")
    ):
        raise ValueError("Invalid native envelope or footer")
    if (
        U32(8)
        or U32(12)
        or blob[16:20] != bytes.fromhex("fe000000")
        or blob[20:24] != bytes.fromhex("f1000000")
        or blob[24:28] != b"FMA0"
        or U32(132) != 136
    ):
        raise ValueError("Not a FileManager file archive")
    version, codec, layout, state = blob[28:32]
    if (
        version
        or codec not in [0, 1]
        or layout not in [0, 1]
        or state not in [127, 255]
        or blob[35]
    ):
        raise ValueError("Unsupported archive format")
    if zlib.crc32(blob[:31] + blob[32:48] + blob[52:136]) != U32(48):
        raise ValueError("Header checksum mismatch")
    extent, stored = U32(36), U32(40)
    prefix = min(stored, 20) if layout else 0
    if extent > 0x80000 or stored > 0x80000 or U32(4) != ((136 + stored - prefix + 5) & ~1):
        raise ValueError("Invalid payload bounds")
    if (
        not U32(52)
        or not struct.unpack_from(">H", blob, 32)[0]
        or max(U32(60), U32(64)) != extent
        or U32(68) > 0x80000
        or extent > U32(68)
        or U32(72) > U32(68)
        or U32(76) > U32(68)
    ):
        raise ValueError("Invalid native metadata")
    original_id = struct.unpack_from(">H", blob, 108)[0]
    if not original_id or original_id == 0xCB or original_id >> 8 != blob[34]:
        raise ValueError("Invalid file identity")
    if b"\0" not in blob[92:108] or b"\0" not in blob[80:87]:
        raise ValueError("Unterminated native strings")
    payload = blob[112 : 112 + prefix] + blob[136 : 136 + stored - prefix]
    if any(x != 255 for x in blob[136 + stored - prefix : -4]) or zlib.crc32(payload) != U32(56):
        raise ValueError("Stored checksum or padding mismatch")
    if not codec:
        if stored != extent:
            raise ValueError("Raw size mismatch")
        data = payload
    else:
        if (
            len(payload) < 34
            or not extent
            or len(blob) >= ((136 + extent - (min(extent, 20) if layout else 0) + 5) & ~1)
        ):
            raise ValueError("Truncated Huffman dictionary")
        counts = struct.unpack_from(">16H", payload)
        symbols = sum(counts)
        if counts[0] or not 1 <= symbols <= 256 or len(payload) < 32 + symbols:
            raise ValueError("Invalid Huffman dictionary")
        alphabet = payload[32 : 32 + symbols]
        if len(set(alphabet)) != symbols:
            raise ValueError("Duplicate Huffman symbols")
        space = 1
        for width in range(1, 16):
            space = space * 2 - counts[width]
            if space < 0:
                raise ValueError("Oversubscribed Huffman tree")
        if space and not (symbols == 1 and counts[1] == 1):
            raise ValueError("Incomplete Huffman tree")
        codes = {}
        code = offset = 0
        for width in range(1, 16):
            for symbol in alphabet[offset : offset + counts[width]]:
                codes[width, code] = symbol
                code += 1
            offset += counts[width]
            code <<= 1
        bits = payload[32 + symbols :]
        position = 0
        result = bytearray()
        while len(result) < extent:
            code = 0
            for width in range(1, 16):
                if position >= len(bits) * 8:
                    raise ValueError("Truncated Huffman data")
                code = code * 2 + ((bits[position // 8] >> (7 - position % 8)) & 1)
                position += 1
                if (width, code) in codes:
                    result.append(codes[width, code])
                    break
            else:
                raise ValueError("Invalid Huffman code")
        if (position + 7) // 8 != len(bits) or any(
            (bits[p // 8] >> (7 - p % 8)) & 1 for p in range(position, len(bits) * 8)
        ):
            raise ValueError("Trailing Huffman data or nonzero padding")
        data = bytes(result)
    if zlib.crc32(data) != U32(44):
        raise ValueError("Decoded checksum mismatch")
    metadata = dict(
        version=version,
        codec=codec,
        layout=layout,
        deleted=state == 127,
        owner=struct.unpack_from(">H", blob, 32)[0],
        group=blob[34],
        serial=U32(52),
        extent=extent,
        current=U32(60),
        saved=U32(64),
        capacity=U32(68),
        reserved=U32(72),
        position=U32(76),
        password=blob[80:87].split(b"\0")[0].decode("latin1"),
        opaque=blob[87],
        flags=U32(88),
        name=blob[92:108].split(b"\0")[0].decode("latin1"),
        original_id=struct.unpack_from(">H", blob, 108)[0],
        tag=struct.unpack_from(">H", blob, 110)[0],
    )
    return data, metadata


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    try:
        data, metadata = Decode(args.archive.read_bytes())
        stem = f"{metadata['serial']:08X}-{metadata['owner']:04X}"
        raw = args.directory / (stem + ".raw")
        info = args.directory / (stem + ".json")
        if raw.exists() or info.exists():
            raise ValueError("Output already exists")
        args.directory.mkdir(parents=True, exist_ok=True)
        with raw.open("xb") as f:
            f.write(data)
        with info.open("x", encoding="utf-8") as f:
            json.dump(metadata, f, indent=2)
            f.write("\n")
        print(f"{raw}: {len(data)} native bytes; metadata in {info}")
    except (ValueError, OSError, struct.error) as error:
        parser.exit(1, f"{error}\n")


if __name__ == "__main__":
    Main()

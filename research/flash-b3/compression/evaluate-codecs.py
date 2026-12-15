#!/usr/bin/env python3
"""Generic stack-only codec experiments; host ratio tests and native MAME timing."""

from pathlib import Path
import argparse
import importlib.util
import json
import os
import random
import subprocess
import sys
import tempfile
import zlib
import lz4.block
import hashlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
NAMES = ["raw", "rle", "lzss-1K", "lzss-2K", "lzss-4K", "huffman", "lz4-2K"]


def Decode(codec, encoded, length):
    data = bytearray()
    i = 0
    if codec == 6:
        return lz4.block.decompress(encoded, uncompressed_size=length)
    if codec == 0:
        assert len(encoded) == length
        return encoded
    if codec == 1:
        while i < len(encoded):
            control = encoded[i]
            i += 1
            if control < 128:
                data += encoded[i : i + control + 1]
                i += control + 1
            else:
                data += bytes([encoded[i]]) * (control - 128 + 3)
                i += 1
    elif codec in (2, 3, 4):
        bits = {2: 6, 3: 5, 4: 4}[codec]
        while len(data) < length:
            flags = encoded[i]
            i += 1
            for bit in range(7, -1, -1):
                if len(data) == length:
                    break
                if flags & (1 << bit):
                    pair = int.from_bytes(encoded[i : i + 2], "big")
                    i += 2
                    distance = (pair >> bits) + 1
                    assert 0 < distance <= len(data)
                    for _ in range((pair & ((1 << bits) - 1)) + 3):
                        data.append(data[-distance])
                else:
                    data.append(encoded[i])
                    i += 1
    else:
        lengths = encoded[:256]
        counts = [0] * 16
        for width in lengths:
            assert width <= 15
            if width:
                counts[width] += 1
        code = 0
        nextCode = [0] * 16
        for width in range(1, 16):
            code = (code + counts[width - 1]) << 1
            nextCode[width] = code
        lookup = {}
        for symbol, width in enumerate(lengths):
            if width:
                lookup[width, nextCode[width]] = symbol
                nextCode[width] += 1
        position = 256 * 8
        while len(data) < length:
            code = 0
            for width in range(1, 16):
                code = (code << 1) | ((encoded[position // 8] >> (7 - position % 8)) & 1)
                position += 1
                if (width, code) in lookup:
                    data.append(lookup[width, code])
                    break
            else:
                raise AssertionError("invalid Huffman code")
        i = (position + 7) // 8
    assert len(data) == length and i == len(encoded)
    return bytes(data)


def Samples(corpus=None):
    rng = random.Random(42)
    samples = {
        "prose": (ROOT / "research/flash-b3/neo-space-and-compression.md").read_bytes()[:32768],
        "C-source": (ROOT / "applets/FileManager/UsbText.c").read_bytes()[:32768],
        "zeros": bytes(32768),
        "random": rng.randbytes(32768),
    }
    if corpus:
        for row in json.loads((HERE / "corpus.json").read_text()):
            raw = (corpus / (row["name"] + ".txt")).read_bytes()
            assert hashlib.sha256(raw).hexdigest() == row["sha256"], (
                "corpus input changed: " + row["name"]
            )
            text = raw.replace(b"\r\n", b"\n")
            marker = text.index(b"*** START OF")
            body = text.index(b"\n", marker) + 1
            samples[row["name"]] = text[body + 4096 : body + 4096 + 32768]
            assert len(samples[row["name"]]) == 32768
    return samples


def Build(out):
    common = ["-std=c99", "-Os", "-Wall", "-Wextra", "-Werror"]
    subprocess.run(
        [
            "cc",
            *common,
            str(HERE / "Codec.c"),
            str(HERE / "Decode.c"),
            str(HERE / "benchmark.c"),
            "-o",
            str(out / "benchmark"),
        ],
        check=True,
    )
    flags = [
        "-m68000",
        "-msoft-float",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-pic",
        "-fno-pie",
        "-fomit-frame-pointer",
        "-fno-stack-protector",
        "-fno-asynchronous-unwind-tables",
        "-fstack-usage",
    ]
    for name in ["Codec", "Decode", "Target"]:
        subprocess.run(
            [
                "m68k-linux-gnu-gcc",
                *common,
                *flags,
                "-c",
                str(HERE / (name + ".c")),
                "-o",
                str(out / (name + ".o")),
            ],
            check=True,
        )
    (out / "target.ld").write_text(
        "SECTIONS { .text 0x20000 : SUBALIGN(2) { *(.entry) *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }"
    )
    subprocess.run(
        [
            "m68k-linux-gnu-ld",
            "-T",
            str(out / "target.ld"),
            str(out / "Target.o"),
            str(out / "Codec.o"),
            str(out / "Decode.o"),
            "-o",
            str(out / "target.elf"),
        ],
        check=True,
    )
    subprocess.run(
        [
            "m68k-linux-gnu-objcopy",
            "-O",
            "binary",
            str(out / "target.elf"),
            str(out / "target.bin"),
        ],
        check=True,
    )
    undefined = subprocess.check_output(
        ["m68k-linux-gnu-nm", "-u", str(out / "target.elf")], text=True
    )
    assert not undefined, undefined
    print("m68k_code_bytes", (out / "target.bin").stat().st_size)
    print("m68k_stack_frames\n" + (out / "Codec.su").read_text())
    print("m68k_decoder_stack_frames\n" + (out / "Decode.su").read_text())
    return out / "target.bin"


def Native(out, model, sample, data, codec, expected, blob):
    path = ROOT / "applets/FileManager/tests/archive-envelopes/run.py"
    sys.path.insert(0, str(path.parent))
    spec = importlib.util.spec_from_file_location("envelope_fixture", path)
    fixture = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(fixture)
    run = out / model / sample / NAMES[codec]
    c, nor, before = fixture.Prepare(run, model, "removed")
    (run / "input.bin").write_bytes(data)
    (run / "expected.bin").write_bytes(expected)
    lua = run / "probe.lua"
    parameters = f"local codec={codec}\nlocal blob={json.dumps(str(blob))}\nlocal length={len(data)}\n"
    text = fixture.InsertProbe(
        parameters + lua.read_text(), (HERE / "CodecProbe.lua").read_text(), "OnRegistered = Launch"
    )
    lua.write_text(text)
    with (run / "mame.log").open("w") as log:
        result = subprocess.run(
            fixture.fixture.Command(run, c, ROOT.parent / "mame/mame"),
            cwd=run,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=90,
        )
    assert result.returncode == 0 and (run / "timing").exists(), (run / "mame.log").read_text()[
        -3000:
    ]
    assert nor.read_bytes() == before, "codec test wrote NOR"
    return json.loads((run / "timing").read_text())


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mame", action="store_true")
    parser.add_argument("--model", choices=["both", "as3000", "neo"], default="both")
    parser.add_argument(
        "--corpus-dir",
        type=Path,
        help="Pinned external prose from corpus.json; no automatic network access",
    )
    parser.add_argument(
        "--codec",
        action="append",
        choices=NAMES,
        help="Limit native timing; host checks still cover every codec",
    )
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="archive-codecs-") as temporary:
        out = Path(temporary)
        blob = Build(out)
        checks = 0
        for name, data in Samples(args.corpus_dir).items():
            source = out / "input"
            source.write_bytes(data)
            for codec, label in enumerate(NAMES):
                destination = out / "encoded"
                command = [
                    str(out / "benchmark"),
                    str(source),
                    str(destination),
                    str(codec),
                    "unused",
                ]
                subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
                encoded = destination.read_bytes()
                assert Decode(codec, encoded, len(data)) == data
                subprocess.run(command, check=True, stdout=subprocess.DEVNULL)
                assert destination.read_bytes() == encoded
                checks += 1
                result = dict(
                    sample=name,
                    input=len(data),
                    codec=label,
                    encoded=len(encoded),
                    raw_deflate=len(zlib.compress(data, wbits=-15)),
                )
                if args.mame and (not args.codec or label in args.codec):
                    for model in ["as3000", "neo"] if args.model == "both" else [args.model]:
                        result[model] = Native(out, model, name, data, codec, encoded, blob)
                print(json.dumps(result), flush=True)
        # Structural boundaries, overlapping matches and short inputs.
        for size in [0, 1, 2, 3, 7, 8, 9, 17, 18, 34, 66, 128, 130, 1024, 2048, 4096]:
            data = (b"abcabc\0" * ((size + 6) // 7))[:size]
            (out / "input").write_bytes(data)
            for codec in range(len(NAMES)):
                subprocess.run(
                    [
                        str(out / "benchmark"),
                        str(out / "input"),
                        str(out / "encoded"),
                        str(codec),
                        "unused",
                    ],
                    check=True,
                    stdout=subprocess.DEVNULL,
                )
                assert Decode(codec, (out / "encoded").read_bytes(), size) == data
                checks += 1
        print("PASS host round trips", checks)


if __name__ == "__main__":
    Main()

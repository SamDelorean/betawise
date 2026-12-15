#!/usr/bin/env python3
"""Real SmallROM restart, retained file, applet scan and INIT acceptance."""

from pathlib import Path
import importlib.util
import argparse
import json
import os
import shutil
import struct
import subprocess
import tempfile
from Plan import Make, CRC, Seal

ACK = 0x7FFFFFFF
RETIRING = 0x3FFFFFFF
from BootBuild import Build as BuildBoot

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]


def Import(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


fixture = Import("native", APP / "tests/flash-engine/NativeFixture.py")
builder = Import("capsule_builder", APP / "build-recovery.py")
PREFIX = str(ROOT / "toolchain/build/install/bin/m68k-elf-")


def Callback(out, slot, model):
    mail = (0x80000 if model == "neo" else 0x40000) - 0x2800
    text = f""".text
.globl Entry
Entry:
 cmpi.l #0x18,4(%sp)
 bne Focus
 move.l (%a5),{mail + 0x310 + slot * 4}
 addq.l #1,{mail + 0x300 + slot * 4}
 lea Entry(%pc),%a0
 move.l %a0,(%a5)
Focus:
 cmpi.l #0x19,4(%sp)
 bne Reply
 move.l #{slot},{mail + 0x320}
Reply:
 move.l #0x41524348,{mail + 0x100}
 move.l 12(%sp),%a0
 clr.l (%a0)
 rts
"""
    source = out / f"Callback{slot}.S"
    source.write_text(text)
    subprocess.run(
        [
            PREFIX + "gcc",
            "-m68000",
            "-mno-os3k-relax",
            "-mno-sep-data",
            "-c",
            str(source),
            "-o",
            str(out / "Callback.o"),
        ],
        check=True,
    )
    subprocess.run(
        [
            PREFIX + "ld",
            "-Ttext=0",
            "-e",
            "Entry",
            str(out / "Callback.o"),
            "-o",
            str(out / "Callback.elf"),
        ],
        check=True,
    )
    subprocess.run(
        [PREFIX + "objcopy", "-O", "binary", str(out / "Callback.elf"), str(out / "Callback.bin")],
        check=True,
    )
    code = (out / "Callback.bin").read_bytes()
    assert len(code) <= 104
    image = fixture.Header(ram=256, flags=0xFF000040, ident=0xF100 if slot == 1 else 0xF102)
    image[0x94 : 0x94 + len(code)] = code
    return image


def BuildFile(out, model):
    ramEnd = 0x80000 if model == "neo" else 0x40000
    flags = [
        "-m68000",
        "-mno-os3k-relax",
        "-mno-sep-data",
        "-mpcrel",
        "-Os",
        "-ffreestanding",
        "-fno-builtin",
        "-fno-pic",
        "-fno-pie",
        "-fomit-frame-pointer",
        "-ffunction-sections",
        "-fdata-sections",
        "-DTEST_MAIL=" + str(ramEnd - 0x2800),
        "-I" + str(ROOT / "os3k"),
        "-I" + str(ROOT / "os3k/build"),
    ]
    subprocess.run(
        [
            PREFIX + "gcc",
            *flags,
            "-c",
            str(HERE / "FileFixture.c"),
            "-o",
            str(out / "FileFixture.o"),
        ],
        check=True,
    )
    script = out / "FileFixture.lds"
    script.write_text(
        "SECTIONS { .text "
        + str(ramEnd - 0x1000)
        + " : { *(.entry) *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.os3k.groups) } }"
    )
    subprocess.run(
        [
            PREFIX + "ld",
            "--gc-sections",
            "-e",
            "FileFixture",
            "-T",
            str(script),
            str(out / "FileFixture.o"),
            str(ROOT / "os3k/build/libos3k.a"),
            "-o",
            str(out / "FileFixture.elf"),
        ],
        check=True,
    )
    subprocess.run(
        [
            PREFIX + "objcopy",
            "-O",
            "binary",
            str(out / "FileFixture.elf"),
            str(out / "FileFixture.bin"),
        ],
        check=True,
    )


def Run(
    run, c, verify, cutAddress=0, cutValue=0, cutSkip=0, refuse=False, expectedInit=1, lostRAM=False
):
    ramEnd = 0x80000 if c["driver"] == "asneo" else 0x40000
    mail = ramEnd - 0x2800
    expected = [c["target"], c["target"] + (256 if verify else 512)]
    constants = dict(
        stub=c["stub"],
        hook=c["hook"],
        flashEnd=0x400000 + c["size"],
        ownedBegin=c["target"],
        ownedEnd=0x800000 if c["driver"] == "asneo" else 0x4C0000,
        verify=verify,
        startup=0x35E6 if c["driver"] == "asneo" else 0x3556,
        progress=0x3DFA if c["driver"] == "asneo" else 0x3D6A,
        fileFixture=str(run / "build/FileFixture.bin"),
        stack=ramEnd - 0x100,
        mail=mail,
        ramEntry=ramEnd - 0x2000,
        helperAddress=ramEnd - 0x1000,
        cutAddress=cutAddress,
        cutValue=cutValue,
        cutSkip=cutSkip,
        a5Table=0x355E if c["driver"] == "asneo" else 0x34CE,
        firstApplet=c["target"],
        refuse=refuse,
        haltAddress=int((run / "build/Failed.txt").read_text()),
        fileFolders=0xFD2 if c["driver"] == "asneo" else 0xF42,
        expectedInit=expectedInit,
        lostRAM=lostRAM,
    )
    if verify:
        constants.update(json.loads((run / "FileState.json").read_text()))
    lua = (
        (run / "native.lua")
        .read_text()
        .replace(
            "local expected={" + str(c["target"]) + "," + str(c["target"] + 512) + "}",
            "local expected={" + ",".join(map(str, expected)) + "}",
        )
    )
    probe = (HERE / "BootProbe.lua").read_text()
    for old, new in [
        (0x1E000, mail),
        (0x1E020, mail + 0x20),
        (0x1E024, mail + 0x24),
        (0x1E030, mail + 0x30),
        (0x1E040, mail + 0x40),
        (0x1F000, mail + 0x100),
        (0x1F100, mail + 0x500),
        (0x1F280, mail + 0x280),
        (0x1F284, mail + 0x284),
        (0x1F286, mail + 0x286),
        (0x1F287, mail + 0x287),
        (0x1F290, mail + 0x290),
        (0x1F292, mail + 0x292),
        (0x1F293, mail + 0x293),
        (0x1F300, mail + 0x300),
        (0x1F310, mail + 0x310),
        (0x1F320, mail + 0x320),
    ]:
        probe = probe.replace(hex(old), hex(new))
        lua = lua.replace(hex(old), hex(new))
    callbacks = """
frameLimit = 36000
checkCanary = false
local MarkerReady = RegistrationReady
RegistrationReady = function()
    return bootSeen and cpu.state.PC.value == idle
        and mem:read_u16(initMarker) == 0x2675 and MarkerReady()
end
OnRegistered = function()
    FinishBoot()
end
"""
    lua = fixture.InsertProbe(lua, probe, callbacks)
    if verify and not lostRAM:
        lua = lua.replace("local resume=false", "local resume=true")
    (run / "probe.lua").write_text(
        "".join("local " + k + "=" + json.dumps(v) + "\n" for k, v in constants.items()) + lua
    )
    for name in ["passed", "failure", "cut", "refused"]:
        (run / name).unlink(missing_ok=True)
    with (run / "mame.log").open("w") as log:
        result = subprocess.run(
            fixture.Command(run, c, ROOT.parent / "mame/mame"),
            cwd=run,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
            timeout=90,
        )
    assert (
        not result.returncode
        and (run / ("cut" if cutAddress else "refused" if refuse else "passed")).exists()
    ), (
        (run / "failure").read_text()
        if (run / "failure").exists()
        else (run / "mame.log").read_text()[-4000:]
    )


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", choices=["as3000", "neo", "both"], default="both")
    parser.add_argument("--case", action="append")
    args = parser.parse_args()

    def Selected(name):
        return not args.case or name in args.case

    with tempfile.TemporaryDirectory(prefix="fm-bootstrap-v2-") as temporary:
        for model in ["as3000", "neo"] if args.model == "both" else [args.model]:
            run = Path(temporary) / model
            c, nor, before = fixture.Prepare(run, model, "removed")
            (run / "native.lua").write_text((run / "probe.lua").read_text())
            cap = builder.Build(run / "build").read_bytes()
            BuildFile(run / "build", model)
            start, hook, shim = BuildBoot(run / "build", model)
            first, second = Callback(run / "build", 1, model), Callback(run / "build", 2, model)
            origin = c["target"] - 0x400000
            before[origin : origin + 256] = first
            before[origin + 512 : origin + 768] = second
            for address, data in [
                (start, shim),
                (hook, bytes.fromhex("4ef9") + start.to_bytes(4, "big")),
            ]:
                offset = address - 0x400000
                assert before[offset : offset + len(data)] == b"\xff" * len(data)
                before[offset : offset + len(data)] = data
            offset = c["patch"] - 0x400000
            assert int.from_bytes(before[offset : offset + 4], "big") & hook == hook
            before[offset : offset + 4] = hook.to_bytes(4, "big")
            nor.write_bytes(before)
            Run(run, c, False)
            assert nor.read_bytes() == before, "baseline changed NOR"
            # Snapshot only disposable emulator SRAM/NOR; never user sessions.
            snapshot = run / "snapshot"
            shutil.copytree(run / "nvram", snapshot)
            unit = 0x10000 if model == "neo" else 0x20000
            firstLength = 0x10000 if model == "neo" else 0x18000
            source0 = 0x490000 if model == "neo" else 0x440000
            source1 = 0x4A0000 if model == "neo" else 0x45A000
            firstImage = first + second + fixture.Header(size=firstLength - 512, flags=0xFE000000)
            secondImage = fixture.Header(size=unit, flags=0xFE000000)
            payload = bytes((i * 19 + 3) & 255 for i in range(2501))
            secondImage[0x88 : 0x88 + len(payload)] = payload
            staged = bytearray(before)
            staged[source0 - 0x400000 : source0 - 0x400000 + len(firstImage)] = firstImage
            n = 0x88 + len(payload)
            staged[source1 - 0x400000 : source1 - 0x400000 + n] = secondImage[:n]
            steps = [
                (c["target"], firstLength, [(source0, 0, firstImage)]),
                (
                    c["target"] + firstLength,
                    unit,
                    [
                        (source1, 0, secondImage[:n]),
                        (source0 + firstLength - 4, unit - 4, bytes.fromhex("cafefeed")),
                    ],
                ),
                (source0, unit, []),
            ]
            if model == "neo":
                steps.append((source1, unit, []))
            journal, plan, images = Make(
                model,
                cap,
                steps,
                catalog=[
                    (c["target"], 0xF100, 256, 0xFF000040),
                    (c["target"] + 256, 0xF102, 256, 0xFF000040),
                ],
            )
            j = journal - 0x400000
            staged[j : j + len(plan)] = plan
            expected = bytearray(staged)
            for address, image, _, _ in images:
                expected[address - 0x400000 : address - 0x400000 + len(image)] = image
            scratch = struct.unpack_from(">I", plan, 31 * 4)[0]
            expected[scratch - 0x400000 : scratch - 0x400000 + unit] = b"\xff" * unit
            struct.pack_into(">II", expected, j + 24, 0, ACK)
            stepOffset = struct.unpack_from(">I", plan, 38 * 4)[0]
            for i in range(len(steps)):
                struct.pack_into(">II", expected, j + stepOffset + i * 28 + 20, 0, 0)
            cases = [
                ("complete", 0, 0, 0),
                ("scratch-erase", scratch, 0x30 if model == "neo" else 0xD0, 0),
                ("scratch-reuse", scratch, 0x30 if model == "neo" else 0xD0, 1),
                ("prepared", journal + stepOffset + 20, 0, 0),
                ("target-erase", c["target"], 0x30 if model == "neo" else 0xD0, 0),
                (
                    "target-program",
                    c["target"] + 0x94,
                    firstImage[0x95 if model == "neo" else 0x94],
                    0,
                ),
                ("applied", journal + stepOffset + 24, 0, 0),
                ("done", journal + 24, 0, 0),
                ("handoff", journal + 28, 0x7F if model == "as3000" else 0xFF, 0),
            ]
            for name, address, value, skip in cases:
                if not Selected(name):
                    continue
                shutil.rmtree(run / "nvram")
                shutil.copytree(snapshot, run / "nvram")
                nor.write_bytes(staged)
                if address:
                    Run(run, c, True, address, value, skip)
                Run(run, c, True)
                after = nor.read_bytes()
                assert after == expected, (
                    name,
                    [
                        (hex(i + 0x400000), a, b)
                        for i, (a, b) in enumerate(zip(after, expected))
                        if a != b
                    ][:8],
                )
                print(
                    "PASS",
                    model,
                    name,
                    "native restart, file, INIT/A5, startup, full NOR",
                    flush=True,
                )

            def Finish(image, active=journal):
                result = bytearray(image)
                o = active - 0x400000
                for address, data, _, _ in images:
                    result[address - 0x400000 : address - 0x400000 + len(data)] = data
                result[scratch - 0x400000 : scratch - 0x400000 + unit] = b"\xff" * unit
                struct.pack_into(">II", result, o + 24, 0, ACK)
                for i in range(len(steps)):
                    struct.pack_into(">II", result, o + stepOffset + i * 28 + 20, 0, 0)
                return result

            def Check(
                name, image, active=journal, refuse=False, scratchChanges=False, afterCopy=False
            ):
                shutil.rmtree(run / "nvram")
                shutil.copytree(snapshot, run / "nvram")
                nor.write_bytes(image)
                Run(run, c, True, refuse=refuse)
                after = nor.read_bytes()
                wanted = bytearray(image) if refuse else Finish(image, active)
                if afterCopy:
                    wanted = Finish(image, active)
                    struct.pack_into(">I", wanted, active - 0x400000 + 28, 0xFFFFFFFF)
                if scratchChanges:
                    wanted[scratch - 0x400000 : scratch - 0x400000 + unit] = after[
                        scratch - 0x400000 : scratch - 0x400000 + unit
                    ]
                assert after == wanted, (
                    name,
                    [
                        (hex(i + 0x400000), a, b)
                        for i, (a, b) in enumerate(zip(after, wanted))
                        if a != b
                    ][:8],
                )
                print(
                    "PASS",
                    model,
                    name,
                    (
                        "refused with native file intact"
                        if refuse
                        else "recovered with native file/INIT/A5 intact"
                    ),
                    flush=True,
                )

            for name in [
                "torn-prepared",
                "torn-erase",
                "program-prefix",
                "torn-applied",
                "torn-done",
                "pending-handoff",
            ]:
                if not Selected(name):
                    continue
                image = bytearray(staged)
                t = c["target"] - 0x400000
                if name in ["torn-done", "pending-handoff"]:
                    image = Finish(image)
                    struct.pack_into(
                        ">I",
                        image,
                        j + (24 if name == "torn-done" else 28),
                        0x00FFFFFF if name == "torn-done" else 0xFFFFFFFF,
                    )
                    if name == "torn-done":
                        struct.pack_into(">I", image, j + 28, 0xFFFFFFFF)
                else:
                    image[scratch - 0x400000 : scratch - 0x400000 + unit] = firstImage + b"\xff" * (
                        unit - len(firstImage)
                    )
                    struct.pack_into(
                        ">I",
                        image,
                        j + stepOffset + 20,
                        0x00FFFFFF if name == "torn-prepared" else 0,
                    )
                    if name == "torn-erase":
                        image[t : t + firstLength] = bytes(
                            b | (0x55 if i % 2 else 0xAA)
                            for i, b in enumerate(image[t : t + firstLength])
                        )
                    if name == "program-prefix":
                        image[t : t + firstLength] = firstImage[:4097] + b"\xff" * (
                            firstLength - 4097
                        )
                    if name == "torn-applied":
                        image[t : t + firstLength] = firstImage
                        struct.pack_into(">I", image, j + stepOffset + 24, 0x0000FFFF)
                Check(name, image)
            other = struct.unpack_from(">I", plan, 34 * 4)[0] + 0x88
            otherOffset = other - 0x400000
            for name in [
                "alternate-bank",
                "generation-wrap",
                "torn-successor",
                "torn-successor-body",
            ]:
                if not Selected(name):
                    continue
                image = bytearray(staged)
                nextPlan = bytearray(plan)
                if not name.startswith("torn-successor"):
                    struct.pack_into(">II", image, j + 24, 0, ACK)
                    for i in range(len(steps)):
                        struct.pack_into(">II", image, j + stepOffset + i * 28 + 20, 0, 0)
                    if name == "generation-wrap":
                        old = bytearray(image[j : j + len(plan)])
                        struct.pack_into(">I", old, 8, 0xFFFFFFFF)
                        Seal(old)
                        image[j : j + len(old)] = old
                    struct.pack_into(">I", nextPlan, 8, 0 if name == "generation-wrap" else 2)
                    Seal(nextPlan)
                else:
                    struct.pack_into(
                        ">I",
                        nextPlan,
                        20,
                        0xFFFFFFFF if name == "torn-successor-body" else 0x43FFFFFF,
                    )
                    if name == "torn-successor-body":
                        nextPlan = nextPlan[:80]
                image[otherOffset : otherOffset + len(nextPlan)] = nextPlan
                Check(name, image, active=journal if name.startswith("torn-successor") else other)
            for name in [
                "bad-envelope-crc",
                "bad-plan-crc",
                "bad-capsule-crc",
                "unsupported-version",
                "unsupported-plan-version",
                "bad-geometry",
                "bad-source",
                "bad-prepared-scratch",
                "bad-catalog",
                "bad-dependency",
                "two-active-banks",
            ]:
                if not Selected(name):
                    continue
                image = bytearray(staged)
                if name == "bad-envelope-crc":
                    image[j + 16] ^= 1
                elif name == "bad-plan-crc":
                    image[j + 208] ^= 1
                elif name == "bad-capsule-crc":
                    image[j + struct.unpack_from(">I", plan, 40 * 4)[0] + 17] ^= 1
                elif name == "bad-source":
                    image[source0 - 0x400000 + 100] ^= 1
                elif name == "bad-prepared-scratch":
                    struct.pack_into(">I", image, j + stepOffset + 20, 0)
                elif name == "two-active-banks":
                    nextPlan = bytearray(plan)
                    struct.pack_into(">I", nextPlan, 8, 2)
                    Seal(nextPlan)
                    image[otherOffset : otherOffset + len(nextPlan)] = nextPlan
                else:
                    changed = bytearray(plan)
                    if name == "unsupported-version":
                        struct.pack_into(">I", changed, 4, 1)
                    elif name == "unsupported-plan-version":
                        struct.pack_into(">I", changed, 212, 1)
                    elif name == "bad-geometry":
                        struct.pack_into(">I", changed, 19 * 4 + 8, 0x4001)
                    elif name == "bad-dependency":
                        o = struct.unpack_from(">I", changed, 39 * 4)[0]
                        struct.pack_into(">I", changed, o + 12, c["target"])
                    else:
                        o = struct.unpack_from(">I", changed, 45 * 4)[0]
                        struct.pack_into(">I", changed, o + 4, 0xF105)
                    Seal(changed)
                    image[j : j + len(changed)] = changed
                Check(
                    name,
                    image,
                    refuse=True,
                    scratchChanges=name == "bad-source",
                    afterCopy=name == "bad-catalog",
                )
            if Selected("retired-peer-erase"):
                shutil.rmtree(run / "nvram")
                shutil.copytree(snapshot, run / "nvram")
                nor.write_bytes(staged)
                Run(run, c, True)
                image = Finish(staged)
                struct.pack_into(">I", image, j + 28, RETIRING)
                old = bytearray(plan)
                struct.pack_into(">I", old, 8, 0)
                struct.pack_into(">II", old, 24, 0, ACK)
                Seal(old)
                for i in range(172):
                    if not 20 <= i < 24:
                        old[i] |= 0x55
                image[otherOffset : otherOffset + len(old)] = old
                nor.write_bytes(image)
                Run(run, c, True, expectedInit=0)
                assert nor.read_bytes() == image, "retired peer caused writes"
                print(
                    "PASS",
                    model,
                    "torn inactive-bank erase ignored only with retirement receipt",
                    flush=True,
                )
                initialState = (run / "FileState.json").read_bytes()
                (run / "FileState.json").write_bytes((run / "CurrentFileState.json").read_bytes())
                struct.pack_into(">I", image, j + 28, ACK)
                nor.write_bytes(image)
                Run(run, c, True, refuse=True)
                assert nor.read_bytes() == image, "unretired corruption authorized writes"
                (run / "FileState.json").write_bytes(initialState)
                print(
                    "PASS", model, "unretired peer corruption refused with file intact", flush=True
                )
            if Selected("lost-ram"):
                savedState = (run / "FileState.json").read_bytes()
                shutil.rmtree(run / "nvram")
                shutil.copytree(snapshot, run / "nvram")
                nor.write_bytes(staged)
                for ram in (run / "nvram" / c["driver"]).iterdir():
                    # Missing SRAM invokes the driver's cold initializer,
                    # including its current reset-vector alias workaround.
                    if ram != nor:
                        ram.unlink()
                Run(run, c, True, lostRAM=True)
                assert nor.read_bytes() == expected, "lost-RAM recovery collateral NOR changes"
                (run / "FileState.json").write_bytes(savedState)
                print(
                    "PASS",
                    model,
                    "lost RAM: complete recovery and ordinary cold initialization",
                    flush=True,
                )
            # Restore a completed image and its resulting RAM for replay.
            if not Selected("replay"):
                continue
            shutil.rmtree(run / "nvram")
            shutil.copytree(snapshot, run / "nvram")
            nor.write_bytes(staged)
            Run(run, c, True)
            # An acknowledged completed transaction must not repeat writes or INIT.
            Run(run, c, True, expectedInit=0)
            assert nor.read_bytes() == expected and "writes=0" in (run / "passed").read_text()
            print("PASS", model, "acknowledged replay: no writes or repeated INIT", flush=True)


if __name__ == "__main__":
    Main()

#!/usr/bin/env python3
"""Real foreground opt-in and USB self-upgrade, never physical devices."""

from pathlib import Path
import argparse
import asyncio
import contextlib
import importlib.util
import json
import os
import socket
import struct
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1]
ROOT = APP.parents[1]
sys.path.insert(0, str(APP / "tests"))
sys.path.insert(0, str(APP / "tests/flash-engine"))
import NativeFixture as fixture
from UsbHost import Host as ASHost
from AppletFixtures import Image
from SmallListReference import Render

spec = importlib.util.spec_from_file_location("neo_usb", APP / "tests/check-usb-neo.py")
neo_usb = importlib.util.module_from_spec(spec)
spec.loader.exec_module(neo_usb)


async def Run(root, model, image, symbols):
    folder = root / model
    c, nor, before = fixture.Prepare(folder, model, "removed")
    neo = model != "as3000"
    before = bytearray(before)
    off = c["target"] - 0x400000
    before[off : off + 8192] = b"\xff" * 8192
    before[off : off + len(image)] = image
    nor.write_bytes(before)
    accepted = asyncio.get_running_loop().create_future()

    async def Accept(r, w):
        assert not accepted.done()
        accepted.set_result((r, w))

    server = None
    if neo:
        server = await asyncio.start_server(Accept, "127.0.0.1", 0)
        port = server.sockets[0].getsockname()[1]
    else:
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
    constants = dict(
        out=str(folder),
        neo=neo,
        directory=c["directory"],
        idle=c["idle"],
        initMarker=c["initMarker"],
        expected=[],
        lcdModule=str(ROOT / "tests/mame/asneo/NeoLCD.lua"),
        forbidden=0,
        repair=False,
        cut="",
        resume=False,
        timing=False,
        gateEnd=0,
        ramEnd=0x80000 if neo else 0x40000,
        flashEnd=0x400000 + c["size"],
        bank0=c["journal"] - (0x10000 if neo else 0x20000),
        bank1=c["journal"],
        activeOffset=symbols["g_active"],
        statsOffset=symbols["g_stats"],
        initialHeader=c["target"],
    )
    notice = lambda title, a, b: Render(
        (ROOT.parent / c["full"]).read_bytes(), title, "Enter:confirm  Esc:cancel", [a, b]
    )
    refs = []
    if neo:
        refs = [
            notice(
                "Enable applet installation?",
                "Direct flash; do not turn off",
                "Apps restart; undo/clipboard cleared",
            ),
            notice(
                "Archive setup (prototype)",
                "Changes recovery ROM permanently",
                "Interruption may stop normal boot",
            ),
            notice(
                "Reserve 192 KiB recovery workspace",
                "Manager erase/compact deletes backups",
                "Do not turn off or remove batteries",
            ),
        ]
    lua = (APP / "tests/flash-engine/NativeBoot.lua").read_text()
    lua = lua.replace("Archive example", "File Manager")
    callbacks = """
frameLimit = 72000
checkCanary = false
DriveKeyboard = function()
    return not started
end
RegistrationReady = function()
    return false
end
"""
    lua = fixture.InsertProbe(lua, (HERE / "Usb.lua").read_text(), callbacks)
    (folder / "probe.lua").write_text(
        "".join(
            "local " + k + "=" + ("{}" if v == [] else json.dumps(v)) + "\n"
            for k, v in constants.items()
        )
        + "local noticeExpected={"
        + ",".join(
            json.dumps("".join("1" if p == 0 else "0" for p in ref.getdata())) for ref in refs
        )
        + "}\n"
        + lua
    )
    link = folder / "link.usb"
    link.write_text(f"socket.127.0.0.1:{port}\n")
    command = fixture.Command(folder, c, ROOT.parent / "mame/mame")
    command[command.index("600")] = "1200"
    command += ["-usbc", str(link)] if neo else ["-usb", f"socket.127.0.0.1:{port}"]
    with (folder / "mame.log").open("w") as log:
        proc = subprocess.Popen(
            command,
            cwd=folder,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=subprocess.STDOUT,
        )
        host = None
        try:
            await neo_usb.WaitFile(folder / "ready", proc, 90)
            r, w = (
                await asyncio.wait_for(accepted, 30)
                if neo
                else await asyncio.open_connection("127.0.0.1", port)
            )
            host = (neo_usb.Host if neo else ASHost)(r, w, folder)

            def Signal(name, text):
                temporary = folder / (name + ".next")
                temporary.write_text(text)
                temporary.replace(folder / name)

            resetSequence = 0

            async def Connect():
                nonlocal resetSequence
                resetSequence += 1
                await host.Request(1)
                Signal("reset-sequence", str(resetSequence))
                await neo_usb.WaitFile(folder / f"reset-armed-{resetSequence}", proc, 20)
                await host.Request(2)
                await neo_usb.WaitFile(folder / f"reset-observed-{resetSequence}", proc, 20)
                async with asyncio.timeout(20):
                    while True:
                        state = (await host.Request(0))[1]
                        if state[1] if neo else state[3] & 0x80:
                            break
                        await asyncio.sleep(0.002)
                desc = await host.Control(0x80, 6, 0x100, n=18)
                assert desc[7] == host.packet_size
                await host.Control(0, 5, 7)
                cfg = await host.Control(0x80, 6, 0x200, n=39)
                assert cfg[20] == (0x82 if model == "neo1" else 0x81)
                host.bulk_in = cfg[20] & 15
                await host.Control(0, 9, 1)

            tid = 0

            async def Op(code, args=(), payload=None, want=0x2001):
                nonlocal tid
                tid += 1
                return await neo_usb.Transaction(host, code, tid, args, payload, want)

            await Connect()
            await Op(0x1002, [1])
            assert struct.unpack("<2I", (await Op(0x1004))[0][0]) == (1, 0x10001)
            (folder / "cancel").touch()
            await neo_usb.WaitFile(folder / "cancelled", proc)
            assert (folder / "cancelled-flash.bin").read_bytes() == before, (
                "cancel changed live NOR"
            )
            (folder / "enable").touch()
            await neo_usb.WaitFile(folder / "enabled", proc, 90)
            await Connect()
            await Op(0x1002, [2])
            assert struct.unpack("<3I", (await Op(0x1004))[0][0]) == (2, 0x10001, 0x30001)
            for ident, payload in [(0xA1F1, image), (0xB123, Image(size=8192, ram=0))]:
                dataset = bytearray(52)
                struct.pack_into("<IHHI", dataset, 0, 0x30001, 0x3000, 0, len(payload))
                name = "UPGRADE.OS3KApp"
                dataset += bytes([len(name) + 1]) + name.encode("utf-16le") + b"\0\0\0\0\0"
                response = (await Op(0x100C, [0x30001, 0], dataset))[1]
                handle = struct.unpack("<3I", response)[2]
                Signal("activation-expected", f"{ident} {handle & ~0x40000000}")
                await Op(0x100D, payload=payload)  # response consumed before restart
                if model == "neo1":
                    assert (await host.Request(6))[0] == 0
                await neo_usb.WaitFile(folder / f"activated-{ident}", proc, 120)
                await Connect()
                await Op(0x1002, [ident])
                objects = (await Op(0x1007, [0x30001, 0, 0]))[0][0]
                assert handle in struct.unpack("<" + "I" * (len(objects) // 4), objects)[1:]
                assert (await Op(0x1009, [handle]))[0][0] == payload
            (folder / "finish").touch()
            await neo_usb.WaitFile(folder / "passed", proc, 30)
            await asyncio.to_thread(proc.wait, timeout=15)
            after = nor.read_bytes()
            a = off
            assert after[a + 16] == 254
            child = Image(size=8192, ram=0)
            expected = bytearray(before)
            expected[off + 16] = 254
            cursor = off + len(image)
            expected[cursor : cursor + len(image)] = image
            cursor += len(image)
            expected[cursor : cursor + len(child)] = child
            unit = 0x10000 if neo else 0x20000
            bank0 = c["journal"] - (0x10000 if neo else 0x20000)
            for a, b in [
                (c["patch"], c["patch"] + 4),
                (0x405A96 if neo else 0x403A96, 0x406000 if neo else 0x404000),
                (bank0, bank0 + 3 * unit),
            ]:
                expected[a - 0x400000 : b - 0x400000] = after[a - 0x400000 : b - 0x400000]
            assert after == expected, "USB activation changed unrelated NOR bytes"
            for bank in [bank0, bank0 + unit]:
                assert after[bank - 0x400000 : bank - 0x400000 + 136] == b"\xff" * 136
            print(
                "PASS",
                model,
                "actual USB opt-in/cancel, bootstrap setup, self upgrade, append, success response, native restart and readback",
                flush=True,
            )
        except BaseException:
            for name in ["debug", "failure"]:
                if (folder / name).exists():
                    print((folder / name).read_text(), flush=True)
            raise
        finally:
            if server:
                server.close()
                await server.wait_closed()
            if host:
                host.log.close()
                host.w.close()
            if proc.poll() is None:
                proc.terminate()
                try:
                    await asyncio.to_thread(proc.wait, timeout=10)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    await asyncio.to_thread(proc.wait, timeout=10)


async def Main():
    p = argparse.ArgumentParser()
    p.add_argument("--model", choices=["as3000", "neo", "neo1"])
    p.add_argument("--output", type=Path)
    args = p.parse_args()
    subprocess.run(["make", "-s", "-C", str(APP), "-j4"], check=True)
    prefix = ROOT / "toolchain/build/install/bin/m68k-elf-nm"
    symbols = {}
    for line in subprocess.check_output(
        [str(prefix), "-P", str(APP / "build/FileManager.elf")], text=True
    ).splitlines():
        f = line.split()
        symbols[f[0]] = int(f[2], 16)
    image = (APP / "build/FileManager.OS3KApp").read_bytes()
    with (
        contextlib.nullcontext(str(args.output))
        if args.output
        else tempfile.TemporaryDirectory(prefix="fm-install-usb-")
    ) as tmp:
        root = Path(tmp)
        root.mkdir(parents=True, exist_ok=True)
        for model in [args.model] if args.model else ["as3000", "neo"]:
            await Run(root, model, image, symbols)


if __name__ == "__main__":
    asyncio.run(Main())

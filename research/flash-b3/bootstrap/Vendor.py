"""Original SmallROM updater over explicit MAME USB sockets, never PyUSB."""

import asyncio
import importlib.util
import json
import os
from pathlib import Path
import socket
import struct
import sys
import time

ROOT = Path(__file__).resolve().parents[3]
WS = ROOT.parent
sys.path.insert(0, str(ROOT / "applets/FileManager/tests"))
from UsbHost import Host as D11Host

spec = importlib.util.spec_from_file_location(
    "bootstrap_neo_peer", ROOT / "applets/FileManager/tests/check-usb-neo.py"
)
neo = importlib.util.module_from_spec(spec)
spec.loader.exec_module(neo)


async def Wait(path, proc, seconds=45):
    async with asyncio.timeout(seconds):
        while not path.exists():
            if (path.parent / "failure").exists():
                raise AssertionError((path.parent / "failure").read_text())
            if proc.returncode is not None:
                raise AssertionError((path.parent / "mame.log").read_text()[-3000:])
            await asyncio.sleep(0.01)


async def Run(run, c, cmd, manual=False):
    accepted = asyncio.get_running_loop().create_future()

    async def Accept(r, w):
        if not accepted.done():
            accepted.set_result((r, w))

    if c["driver"] == "asneo":
        server = await asyncio.start_server(Accept, "127.0.0.1", 0)
        port = server.sockets[0].getsockname()[1]
        link = run / "link.usb"
        link.write_text(f"socket.127.0.0.1:{port}\n")
        cmd += ["-usbc", str(link)]
    else:
        server = None
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        cmd += ["-usb", f"socket.127.0.0.1:{port}"]
    host = None
    with (run / "mame.log").open("w") as log:
        proc = await asyncio.create_subprocess_exec(
            *cmd,
            cwd=run,
            env=dict(os.environ, SDL_VIDEODRIVER="dummy"),
            stdout=log,
            stderr=asyncio.subprocess.STDOUT,
        )
        try:
            await Wait(run / "updater-entry", proc)
            if server:
                r, w = await asyncio.wait_for(accepted, 10)
                host = neo.Host(r, w, run)
            else:
                r, w = await asyncio.open_connection("127.0.0.1", port)
                host = D11Host(r, w, run)
            await host.Request(1 if server else 7)  # power only; SmallROM probes inactive INT
            (run / "usb-powered").touch()
            deadline = time.monotonic() + 20
            while True:
                status, p = await host.Request(0)
                assert status == 0
                if p[1]:
                    break
                if not p[0]:
                    await host.Request(
                        1 if server else 7
                    )  # modeled chip reset drops VBUS; cable remains attached
                if time.monotonic() > deadline:
                    raise TimeoutError("SmallROM SoftConnect")
                await asyncio.sleep(0.005)
            print("Vendor: connected", c["driver"], flush=True)
            if server:
                originalRequest = host.Request

                async def Logged(op, ep=0, p=b""):
                    result = await originalRequest(op, ep, p)
                    host.log.write(
                        json.dumps(
                            dict(op=op, ep=ep, out=p.hex(), status=result[0], data=result[1].hex())
                        )
                        + "\n"
                    )
                    host.log.flush()
                    return result

                host.Request = Logged
            await host.Request(2)
            if server:
                (run / "bus-reset").touch()
                await Wait(run / "bus-reset-serviced", proc)
            print("Vendor: bus reset", flush=True)
            descriptor = await host.Control(0x80, 6, 0x100, n=18)
            print("Vendor: device descriptor", descriptor.hex(), flush=True)
            assert descriptor[:2] == b"\x12\x01" and descriptor[8:12] == bytes.fromhex(
                "1e0801bd"
            ), descriptor.hex()
            assert descriptor[7] == (64 if server else 8)
            await host.Control(0, 5, 7)
            config = await host.Control(0x80, 6, 0x200, n=32)
            assert config[2:4] == b"\x20\0" and config[18:20] == b"\x07\x05"
            endpoints = [config[offset + 2] for offset in (18, 25)]
            in_ep = next(ep & 15 for ep in endpoints if ep & 128)
            assert next(ep & 15 for ep in endpoints if not ep & 128) == 1
            await host.Control(0, 9, 1)
            if server:
                await host.Control(2, 1, index=1)
                await host.Control(2, 1, index=0x80 | in_ep)

            async def Read():
                return await host.Packet(5, in_ep)

            await host.BulkOut(b"\x01")
            version = await Read()
            assert len(version) == 2 and int.from_bytes(version, "big") >= 0x220, version
            await host.BulkOut(b"?\xff\0reset")
            await host.BulkOut(b"?Swtch\0\0")
            assert await Read() == b"Switched"

            async def Command(code, arg=0, short=0, want=None):
                body = bytes([code]) + arg.to_bytes(4, "big") + short.to_bytes(2, "big")
                await host.BulkOut(body + bytes([sum(body) & 255]))
                reply = await Read()
                assert len(reply) == 8 and sum(reply[:7]) & 255 == reply[7], reply.hex()
                if want is not None:
                    assert reply[0] == want, (hex(code), reply.hex())
                return reply

            await Command(0x18, want=0x56)
            await Command(0x16, want=0x54)
            # Buffer staging exercises actual native receive/checksum, not flash.
            payload = bytes((i * 19 + 7) & 255 for i in range(64))
            await Command(2, len(payload), sum(payload) & 65535, want=0x42)
            await host.BulkOut(payload)
            reply = await Read()
            assert len(reply) == 8 and reply[0] == 0x43, reply.hex()
            if not manual:
                # Execute a real addressed sector erase/program in owned disposable journal
                # storage, verify readback in the guest, then erase it to clear the fault.
                await Command(
                    0x17, c["journal"], (0x20000 if not server else 0x10000) // 1024, want=0x55
                )
                await Command(2, len(payload), sum(payload) & 65535, want=0x42)
                await host.BulkOut(payload)
                assert (await Read())[0] == 0x43
                await Command(0x0B, want=0x47)
                (run / "verify-vendor").write_bytes(payload)
                await Wait(run / "vendor-verified", proc)
                await Command(0x16, want=0x54)
                await Command(
                    0x17, c["journal"], (0x20000 if not server else 0x10000) // 1024, want=0x55
                )
                await Command(8, want=0x52)
                await host.Request(6)  # unplug; allow native normal boot after repair
                (run / "vendor-restart").touch()
            else:
                (run / "vendor-complete").touch()
            await Wait(run / "passed", proc, 60)
            await asyncio.wait_for(proc.wait(), 10)
            assert proc.returncode == 0
            return {
                "vendor_protocol": version.hex(),
                "device_descriptor": descriptor.hex(),
                "native_flash_repair": not manual,
            }
        finally:
            if host:
                host.w.close()
                host.log.close()
            if proc.returncode is None:
                proc.terminate()
                try:
                    await asyncio.wait_for(proc.wait(), 3)
                except asyncio.TimeoutError:
                    proc.kill()
                    await proc.wait()
            if server:
                server.close()
                await server.wait_closed()

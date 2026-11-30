#!/usr/bin/env python3
"""Static checks for the legacy AlphaWord/Get Utility USB command interface.

Print JSON. Does not open USB, run vendor software or evaluate screens.
The host scan covers resolved x86 import/thunk references, not arbitrary code.
"""
import hashlib
import json
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
APPS = ROOT / "Ghidra/Alphasmart Neo/SmartApplets"
HOST = ROOT / ("Ghidra/NEOManager3_9_3USPC-extracted/payload/Program Files/"
               "AlphaSmart/AlphaSmart Manager 2")


def require(value, message):
    if not value:
        raise ValueError(message)


def read_image(path, digest):
    data = path.read_bytes()
    actual = hashlib.sha256(data).hexdigest()
    require(actual == digest, f"Image changed: {path}")
    return data, {"path": str(path.relative_to(ROOT)), "sha256": actual,
                  "bytes": len(data)}


def main():
    app, app_id = read_image(APPS / "alphawordplus.os3kapp",
        "a8ae516734a0e0b2e19d51ffb7dff3893074ca733fa40207cbff7ead1433f29e")
    rom, rom_id = read_image(APPS / "os3kneorom.os3kos",
        "32fe55bb50c1b58326bd303f14973b8402ddf8bf6662b210e4d5e9f931c7e6c0")
    expected = {
        0x01: 0x9194, 0x02: 0x91D8, 0x03: 0x9222, 0x04: 0x923A,
        0x05: 0x9264, 0x06: 0x92AA, 0x07: 0x93D6, 0x08: 0x95B0,
        0x09: 0x9646, 0x0A: 0x9650, 0x18: 0x965A, 0x1D: 0x9666,
        0x1E: 0x9676, 0x1F: 0x9684,
    }
    actual = {}
    for index, command in enumerate(app[0x9186:0x9194]):
        offset = 0x916A + (13 - index) * 2
        actual[command] = 0x916A + int.from_bytes(app[offset:offset + 2],
                                               "big", signed=True)
    require(actual == expected, "Command table changed")
    strings = {}
    for number in (0x54, 0x55):
        offset = int.from_bytes(app[0x14374 + 4 * number:0x14378 + 4 * number], "big")
        strings[hex(number)] = app[offset:app.index(0, offset)].decode("ascii")
    require(strings["0x54"] == "Connected to Get Utility. All AlphaSmart",
            "USB session identification changed")
    require(strings["0x55"] == "keys except on/off are inactive.",
            "USB session identification continuation changed")
    site = 0x44115E - 0x410000
    require(rom[site:site + 6] == bytes.fromhex("48790000a000"),
            "ROM automatic AlphaWord selection changed")
    host_results = []
    for name, digest, thunk, iat in [
        ("NEOManager.exe", "2b06bdd3ab5c04bef45ad128fde24c0e7db24796d21c8083a90eeefa5973cc12",
         0x48EC84, 0x49F038),
        ("AlphaSmartManager2.exe", "80eb8f777f9c57c942eee02fc0c026b5f5598de736201184e3830c612210d4b7",
         0x46BA4C, 0x478038),
    ]:
        path = HOST / name
        _, identity = read_image(path, digest)
        imports = subprocess.check_output(["objdump", "-p", str(path)], text=True)
        require("AsUSBCommSwitchToApplet" in imports, "Missing switch import")
        listing = subprocess.check_output(["objdump", "-d", str(path)], text=True).splitlines()
        calls = []
        iat_refs = []
        for index, line in enumerate(listing):
            if f"0x{iat:x}" in line:
                iat_refs.append(line.strip())
            if re.search(r"\bcall\s+0x%x\b" % thunk, line):
                previous = listing[index - 1]
                require(re.search(r"\bpush\s+\$0x0\s*$", previous),
                        f"Nonzero/unresolved applet selection: {line}")
                calls.append({"call_address": line.split(":")[0].strip(),
                              "selected_applet_id": 0})
        require(len(calls) == 11, "Unexpected switch-call census")
        require(len(iat_refs) == 1 and "jmp" in iat_refs[0] and
                f"{thunk:x}:" in iat_refs[0], "Unexpected direct IAT reference")
        host_results.append({"image": identity, "switch_thunk": hex(thunk),
                             "switch_iat": hex(iat), "resolved_calls": calls})
    print(json.dumps({
        "result": "PASS static identity/table/string/import-call checks",
        "date": "2026-11-30",
        "scope": "Not runtime USB, Get Utility host binary or Mac binary acceptance",
        "images": [app_id, rom_id],
        "command_destinations": {f"{k:02x}": f"{v:08x}" for k, v in actual.items()},
        "session_string_ids": strings,
        "rom_automatic_A000_selection": "0x44115e",
        "host_switch_calls": host_results,
    }, indent=2))


if __name__ == "__main__":
    main()

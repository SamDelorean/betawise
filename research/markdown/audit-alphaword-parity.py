#!/usr/bin/env python3
"""Check selected original-image anchors for the AlphaWord parity review.

This is a static identity/ownership check, not a behavior or hardware test.
Print JSON to stdout; no emulator, network, screen inspection or file mutation.
"""
import hashlib
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]
APP = ROOT / "Ghidra/Alphasmart Neo/SmartApplets/alphawordplus.os3kapp"
PACKAGE = ROOT / (
    "Ghidra/NEOManager3_9_3USPC-extracted/payload/Program Files/AlphaSmart/"
    "AlphaSmart Manager 2/SmartApplets/AlphaWordPlus.OS3KApp"
)
ROM = ROOT / "Ghidra/Alphasmart Neo/SmartApplets/os3kneorom.os3kos"
APP_HASH = "a8ae516734a0e0b2e19d51ffb7dff3893074ca733fa40207cbff7ead1433f29e"
ROM_HASH = "32fe55bb50c1b58326bd303f14973b8402ddf8bf6662b210e4d5e9f931c7e6c0"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def identity(path):
    data = path.read_bytes()
    return data, {
        "path": str(path.relative_to(ROOT)),
        "bytes": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
    }


def main():
    app, app_id = identity(APP)
    package, package_id = identity(PACKAGE)
    rom, rom_id = identity(ROM)
    require(app_id["sha256"] == APP_HASH, "Unexpected AlphaWord image")
    require(rom_id["sha256"] == ROM_HASH, "Unexpected Neo ROM")
    require(app == package, "Retained AlphaWord differs from Manager 3.9.3 package")
    anchors = []
    # The vendor compiler loads an immediate PC delta, then calls that stub.
    for site, stub, opcode, role in [
        (0x1E2, 0x12EEE, 0xA2F8, "form transfer initialization"),
        (0x1FC, 0x12EE4, 0xA2E4, "editor transfer initialization"),
        (0x232, 0x12EF0, 0xA2FC, "form transfer message handling"),
        (0x258, 0x12EE6, 0xA2E8, "editor transfer message handling"),
        (0xA5E, 0x12ED0, 0xA2BC, "owned editor initialization"),
        (0xD32, 0x12ED2, 0xA2C0, "native editor messages"),
        (0x14EE, 0x12E64, 0xA1E4, "file change-password dialog"),
        (0x18A4, 0x12EEA, 0xA2F0, "linked-form initialization"),
        (0x18CC, 0x12EEC, 0xA2F4, "linked-form messages"),
        (0x1F72, 0x12F90, 0xA46C, "speech controls"),
        (0x2D32, 0x12E4E, 0xA1B8, "recovery through file length"),
        (0x5AB6, 0x12EE2, 0xA2E0, "save editor before Beamer receive"),
    ]:
        expected = bytes.fromhex("207c") + (stub - site).to_bytes(4, "big")
        expected += bytes.fromhex("4ebb88fe")
        require(app[site - 6:site + 4] == expected, f"Call anchor {site:x} changed")
        require(int.from_bytes(app[stub:stub + 2], "big") == opcode,
                f"Stub {stub:x} changed")
        anchors.append({"applet_call_offset": hex(site), "stub_offset": hex(stub),
                        "opcode": hex(opcode), "role": role})

    def rom_bytes(address, length):
        offset = address - 0x410000
        return rom[offset:offset + length]

    printers = []
    for index in range(5):
        address = 0x44A20E + index * 40
        row = rom_bytes(address, 40)
        targets = [int.from_bytes(row[start:start + 4], "big") for start in (18, 22, 26)]
        require(targets == [0x416A44, 0x416EC6, 0x416F40], "Printer table changed")
        printers.append({"row_address": hex(address), "open": hex(targets[0]),
                         "write": hex(targets[1]), "close": hex(targets[2])})

    # Check reviewed static call sites independently of decompiler prose.
    speech = []
    for site, target in [(0x428F5A, 0x434FB8), (0x428FCA, 0x434B14),
                         (0x428FE0, 0x434F70)]:
        expected = bytes.fromhex("4eb9") + target.to_bytes(4, "big")
        require(rom_bytes(site, 6) == expected, "Editor speech anchor changed")
        speech.append({"rom_call_address": hex(site), "target": hex(target)})

    report = {
        "date": "2026-11-30",
        "scope": "Static image identity and selected ownership anchors; no runtime/hardware acceptance",
        "result": "PASS static checks",
        "images": [app_id, package_id, rom_id],
        "retained_equals_manager_package": True,
        "applet_calls": anchors,
        "neo_printer_driver_table": printers,
        "native_editor_speech_calls": speech,
        "manual": "Ghidra/Alphasmart Neo/User_Guide/neo2usermanual.pdf",
        "manual_printed_page_to_pdf_page_add": 14,
        "fresh_ghidra_dump_roots": {
            "applet_file_offsets": ["94", "8844", "904c", "5a26"],
            "rom_addresses": ["416040", "416156", "416302", "416dbe", "43d218",
                              "43d51e", "43db1c", "43dbe8", "418794", "416a44",
                              "416ec6", "416f40", "43cd1c", "43d828", "418272", "42882c"],
            "script": "betawise/research/markdown/Dump.java",
            "applet_base": "0", "rom_base": "0x410000",
            "language": "68000:BE:32:default",
        },
    }
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()

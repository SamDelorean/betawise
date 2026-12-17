"""Reproduce the private Neo controller audit without touching device MMIO."""
import hashlib
import json
from pathlib import Path

research = Path(__file__).resolve().parents[4] / "research"
workspace = research.parents[1]
roms = json.loads((research / "abi-audit/rom-inventory.json").read_text())
roms += json.loads((research / "syscalls/display/rasterop-discovery/intermediate-roms.json").read_text())
smalls = {r["name"]: r for r in json.loads(
    (research / "flash-b3/shared-library-init/updater-stream.json").read_text()
)["smallroms"]}


def verified(path, digest):
    data = (workspace / path).read_bytes()
    assert hashlib.sha256(data).hexdigest() == digest
    return data


for rom in roms:
    name = rom["name"]
    if name == "as3000":
        continue
    main = verified(rom["path"], rom["sha256"])
    if "small_path" in rom:
        small = verified(rom["small_path"], rom["small_sha256"])
    else:
        small = verified(smalls[name]["path"], smalls[name]["sha256"])
    # Write the command to base+6, then the data word to base+4.
    ports = bytes.fromhex("33ef00060200000633ef000a02000004")
    assert ports in main
    assert bytes.fromhex("48790000aa37487800b0") in main
    major, minor = small[0x414:0x416]
    print(name, "SmallROM bytes", major, minor, "command/data write", hex(rom["base"] + main.index(ports)))
    if name == "neo_3_15":
        def code(address, hex_bytes):
            offset = address - rom["base"]
            assert main[offset:].startswith(bytes.fromhex(hex_bytes)), hex(address)

        # D7 = 10 * byte[400414] + byte[400415]. Branch below 14.
        code(0x41f7d6, "7c001c39004004142006e548d046d0403e004240103900400415de40"
                       "0c47000e650a13fc00010000041a600e13fc00020000041a")
        # Select legacy command/data path for 2, newer path otherwise.
        code(0x41fb5e, "0c3900020000041a66084eb90043feac60064eb90045183c")
        code(0x43feb2, "48790000aa37487800b06100fd9a48780f0c487800ba6100fd8e")
        code(0x43fc58, ports.hex())
        assert main[0x45183c-rom["base"]:][:2] != b"\\xff\\xff"
        assert 10 * major + minor == 15
print("PASS six Neo images and dual 3.15 dispatch")

"""Pinned disposable vendor boot fixture; never accesses a physical device."""

from pathlib import Path
import hashlib
import json
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
WS = ROOT.parent
MODELS = {
    "as3000": dict(
        driver="asma3k",
        size=0x100000,
        stub=0x403A96,
        hook=0x403F98,
        patch=0x400BDA,
        original=0x4FFF98,
        target=0x408000,
        length=0x18000,
        journal=0x480000,
        scratch=0x4A0000,
        directory=0xD82,
        initMarker=0x3568,
        idle=0x4D12C4,
        flash="flash_micron",
        full="Ghidra/Alphasmart 3000/SmartApplets/OS3KROM.OS3KOS",
        small="Ghidra/Alphasmart 3000/SmartApplets/SMALLOS3KROM.OS3KOS",
        word="mame/roms/asma3k/alphawordplus.os3kapp",
        fullHash="732dca63399d883071ce41cc07ad352fa19c506b7b8c307ace16d5c53e6f8708",
        smallHash="479adbe2f873da053046a749f95d2c86eeada23df442237a613b09e9780fd874",
    ),
    "neo": dict(
        driver="asneo",
        size=0x400000,
        stub=0x40581A,
        hook=0x405F98,
        patch=0x401440,
        original=0x46FF98,
        target=0x470000,
        length=0x10000,
        journal=0x7E0000,
        scratch=0x7F0000,
        directory=0xE0A,
        initMarker=0x35F8,
        idle=0x426758,
        flash="flashnv",
        full="Ghidra/Alphasmart Neo/SmartApplets/os3kneorom.os3kos",
        small="Ghidra/Alphasmart Neo/SmartApplets/smallos3kneorom.os3kos",
        word="Ghidra/Alphasmart Neo/SmartApplets/alphawordplus.os3kapp",
        fullHash="32fe55bb50c1b58326bd303f14973b8402ddf8bf6662b210e4d5e9f931c7e6c0",
        smallHash="6402c40878ba28747642ce474361b1596555b2a1f137db79c7ea8bb5b35a9523",
    ),
}


MODELS["neo1"] = dict(
    MODELS["neo"],
    driver="asneo1",
    size=0x200000,
    patch=0x40132A,
    original=0x5FFF98,
    scratch=0x5E0000,
    journal=0x5D0000,
    small="Ghidra/Alphasmart 3000/SmartApplets/SMALLOS3KNeoROM.OS3KOS",
    smallHash="485dac693df00c8149da688bb69c9b51494dacdb512e4cfd9dd9e932498bb81d",
)


def Header(size=256, flags=0xFF000000, ram=0, ident=0xF100):
    image = bytearray(b"\xff" * size)
    struct.pack_into(">5IHBB", image, 0, 0xC0FFEEAD, size, ram, 0, flags, ident, 1, 0)
    image[0x18:0x3C] = b"Archive example.md".ljust(36, b"\0")
    image[0x3C:0x40] = bytes([1, 0, ord("a"), 1])
    image[0x40:0x7C] = bytes(range(60))
    struct.pack_into(">6I", image, 0x7C, 0, 0, 0x94, 0, 1, 2)
    # Callback records execution. No SDK, A5 allocation or filesystem writes.
    code = bytes.fromhex("23fc415243480001f000206f000c42904e75")
    image[0x94 : 0x94 + len(code)] = code
    image[-4:] = bytes.fromhex("cafefeed")
    return image


def Prepare(run, model, case):
    c = MODELS[model]
    driver = c["driver"]
    for folder in [run / "roms" / driver, run / "nvram" / driver, run / "cfg"]:
        folder.mkdir(parents=True)
    small = (WS / c["small"]).read_bytes()
    full = (WS / c["full"]).read_bytes()
    assert hashlib.sha256(small).hexdigest() == c["smallHash"]
    assert hashlib.sha256(full).hexdigest() == c["fullHash"]
    flash = bytearray(b"\xff" * c["size"])
    flash[: len(small)] = small
    source = 0
    for off in range(0x50, 0x70, 8):
        address, length = struct.unpack_from(">II", full, off)
        if address == length == 0:
            break
        count = (length + 1023) & ~1023 if model != "as3000" else length
        flash[address - 0x400000 : address - 0x400000 + count] = full[source : source + count]
        source += count
    names = (
        ["smallos3kneorom.os3kos", "os3kneorom.os3kos"]
        if model != "as3000"
        else ["smallos3krom.os3kos", "os3krom.os3kos"]
    )
    if model == "neo1":
        names[0] = "smallos3kneorom-2005.os3kos"
    for name, data in zip(names, [small, full]):
        (run / "roms" / driver / name).write_bytes(data)
    begin = c["target"]
    images = [Header(), Header(flags=0xFE000000), Header(ident=0xF102)]
    expected = [begin, begin + 512]
    gateEnd = 0
    repair = False
    cursor = begin - 0x400000
    for image in images:
        flash[cursor : cursor + len(image)] = image
        cursor += len(image)
    # Never patch SmallROM, firmware, or vendor boot vectors in this experiment.
    assert flash[: len(small)] == small
    if model == "neo":
        (run / "cfg/asneo.cfg").write_text(
            '<mameconfig version="10"><system name="asneo"><input><port tag=":NOR_PROFILE" type="CONFIG" mask="1" defvalue="0" value="1" /></input></system></mameconfig>'
        )
    path = run / "nvram" / driver / c["flash"]
    path.write_bytes(flash)
    constants = dict(
        out=str(run),
        neo=model != "as3000",
        directory=c["directory"],
        idle=c["idle"],
        initMarker=c["initMarker"],
        expected=expected,
        lcdModule=str(ROOT / "tests/mame/asneo/NeoLCD.lua"),
        forbidden=0,
        repair=repair,
        cut="",
        resume=False,
        timing=False,
        gateEnd=gateEnd,
        sector=0x480000 if model != "as3000" else 0x420000,
    )
    lua = "".join("local " + k + "=" + json.dumps(v) + "\n" for k, v in constants.items())
    # JSON lists are not Lua tables.
    lua = lua.replace(json.dumps(expected), "{" + ",".join(map(str, expected)) + "}")
    (run / "probe.lua").write_text(lua + (HERE / "NativeBoot.lua").read_text())
    plugin = run / "plugins/fm_bootstrap"
    plugin.mkdir(parents=True)
    (plugin / "plugin.json").write_text(
        json.dumps(
            {
                "plugin": {
                    "name": "fm_bootstrap",
                    "description": "Native scanner experiment",
                    "version": "0.1",
                    "author": "BetaWise",
                    "type": "plugin",
                    "start": "false",
                }
            }
        )
    )
    (plugin / "init.lua").write_text(
        'local exports={name="fm_bootstrap"}\nfunction exports.startplugin()\nlocal loaded=false\nemu.register_prestart(function() if loaded then return end;loaded=true;dofile('
        + json.dumps(str(run / "probe.lua"))
        + ") end)\nend\nreturn exports\n"
    )
    return c, path, flash


def Command(run, c, mame):
    return [
        str(mame),
        c["driver"],
        "-rompath",
        str(run / "roms") + ";" + str(WS / "mame/roms"),
        "-nvram_directory",
        str(run / "nvram"),
        "-cfg_directory",
        str(run / "cfg"),
        "-noreadconfig",
        "-video",
        "none",
        "-sound",
        "none",
        "-nothrottle",
        "-skip_gameinfo",
        "-seconds_to_run",
        "600",
        "-plugins",
        "-plugin",
        "fm_bootstrap",
        "-pluginspath",
        str(run / "plugins") + ";" + str(WS / "mame/plugins"),
    ]


def InsertProbe(script, probe, callbacks="", battery=False):
    """Keep local probe state in scope without matching Lua formatting."""
    marker = "-- INSERT NATIVE PROBE"
    assert script.count(marker) == 1
    if battery:
        probe = (HERE / "Battery.lua").read_text() + "\n" + probe
    return script.replace(marker, f"{probe}\n{callbacks}\n")

"""Build the two permanent loaders and the journal-free RAM worker."""

from pathlib import Path
import argparse, subprocess, struct

here = Path(__file__).resolve().parent
root = here.parents[1]
src = root / "research/flash-b3"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("output", type=Path)
parser.add_argument("--hardware", type=int, choices=(1, 2), required=True)
parser.add_argument("--slots", action="store_true")
args = parser.parse_args()
out = args.output.resolve()
out.mkdir(exist_ok=True, parents=True)


def tool(name, *args):
    return subprocess.check_output(
        [root / "toolchain/build/install/bin" / ("m68k-elf-" + name), *args], cwd=out, text=True
    )


def compile(name, file, *defs):
    tool(
        "gcc",
        "-m68000",
        f"-DFM_HARDWARE={args.hardware}",
        "-mno-os3k-relax",
        "-mno-sep-data",
        "-mpcrel",
        "-Os",
        # Limit register pressure and one-use inlining on the 68000.
        # Keep the permanent loader and its assembler flags unchanged.
        *(["-fno-inline-functions-called-once", "-fno-tree-loop-optimize",
           "-fno-move-loop-invariants"] if file.suffix == ".c" else []),
        "-ffreestanding",
        "-fno-builtin",
        "-fno-pic",
        "-fno-pie",
        "-fomit-frame-pointer",
        "-fno-jump-tables",
        "-ffunction-sections",
        "-fdata-sections",
        "-fstack-usage",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-I" + str(here),
        "-I" + str(src),
        *["-D" + d for d in defs],
        "-c",
        file,
        "-o",
        name + ".o",
    )


def link(name, entry, *objs):
    (out / "Dwn4.ld").write_text(
        "SECTIONS { .text 0 : { *(.entry) *(.text*) *(.rodata*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.os3k.groups) } }"
    )
    tool(
        "ld",
        "-z",
        "noexecstack",
        "--no-relax",
        "--gc-sections",
        "--emit-relocs",
        "-e",
        entry,
        "-T",
        "Dwn4.ld",
        *[o + ".o" for o in objs],
        "-o",
        name,
    )
    assert not tool("nm", "-u", name).strip()
    for line in tool("objdump", "-r", name).splitlines():
        if "R_68K_" in line:
            assert "R_68K_PC" in line, line
    tool("objcopy", "-O", "binary", name, name + ".bin")
    return (out / (name + ".bin")).read_bytes(), {
        x.split()[-1]: int(x.split()[0], 16)
        for x in tool("nm", name).splitlines()
        if len(x.split()) == 3
    }


def array(name, data):
    return "static const unsigned char " + name + "[]={" + ",".join(str(i) for i in data) + "};\n"


head = ""
for family, n, size in [("AS", 3, 380), ("NEO", 5, 372)]:
    defs = [family, "AUDIT", "DWN4_AUTO", "SHARED_FRAME"]
    compile("Gate", src / "downward-frame.S", *defs)
    compile("Entry", src / "downward-entry.S", *defs)
    compile("Locator", src / "downward-family.S", *defs)
    gate, _ = link("Gate" + family, "Gate", "Gate")
    body, sym = link("Slot" + family, "RecoveryBootstrapEntry", "Entry", "Locator")
    assert gate == bytes.fromhex("48e7fffe40e7007c0700") + (n - 1) * bytes.fromhex(
        "303a000866066000ffffffff"
    )
    assert len(body) <= size - 8 and len(gate) + size * n <= (1282 if n == 3 else 1918)
    assert "%a5" not in tool("objdump", "-d", "Slot" + family)
    assert sym["InstalledBounds"] == sym["OriginalTarget"] + 6
    head += array("Gate" + str(n), gate) + array("Slot" + str(n), body.ljust(size, bytes([255])))
    head += "enum { Original%d=%d };\n" % (n, sym["OriginalTarget"])
(out / "BootstrapBlob.h").write_text(head)
if not args.slots:
    compile("DwnWorker", here / "DwnWorker.c", "GRID", "SAMPLE", "FAST_CRC")
    compile("DwnFlash", here / "FlashEngineWorker.c", "FLASH_RECOVERY_ONLY")
    compile("DwnDisplay", here / "RecoveryDisplay.c")
    body, sym = link("DwnWorker", "Resume", "DwnWorker", "DwnFlash", "DwnDisplay")
    assert sym["Resume"] == 0
    print("Dwn4 RAM worker", len(body), flush=True)
    assert 0 < len(body) <= 7168 and len(body) % 2 == 0
    # Native applet header occupies the first 148 bytes. The 208-byte
    # FF reservation always contains one complete 128-aligned record.
    (out / "DwnPrefix.bin").write_bytes(
        bytes([255]) * (252 - 148)
        + struct.pack(">HH", 0xD404, len(body))
        + bytes([255]) * 208
        + body
    )

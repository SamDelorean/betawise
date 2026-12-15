#!/usr/bin/env python3
"""Build a disposable MAME variant; do not edit sources or replace workspace MAME.

Prototype adapter: normalize byte accesses at the 16-bit ISP1763 interface and
report physical VBUS independently of OTG_DISABLE. Both limitations are recorded
in README; this is not a production emulator patch or physical wiring proof.
"""

from pathlib import Path
import argparse
import json
import shlex
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
WS = HERE.parents[4]
MAME = WS / "mame"
PROJECT = MAME / "build/projects/sdl/mamealphasmartusb/gmake-linux"


def Build(out):
    out.mkdir(parents=True, exist_ok=True)
    source = (MAME / "src/mame/skeleton/alphasneo.cpp").read_text()
    original = """        return result;
    }
    void usb_w(offs_t offset,u16 data,u16 mem_mask=0xffff) {
        m_usb.write(u16(offset<<1),data,mem_mask);"""
    replacement = """        return mem_mask==0xff00 ? u16(result<<8) : result;
    }
    void usb_w(offs_t offset,u16 data,u16 mem_mask=0xffff) {
        if(mem_mask==0xff00){data>>=8;mem_mask=0x00ff;}
        m_usb.write(u16(offset<<1),data,mem_mask);"""
    assert source.count(original) == 1
    (out / "alphasneo.cpp").write_text(source.replace(original, replacement))
    header = (MAME / "src/mame/skeleton/neo_isp1763.h").read_text()
    old = "((m_vbus && (m_regs[0xe4/2]&0x400U))?0x100U:0U)"
    assert header.count(old) == 1
    header = header.replace(old, "(m_vbus?0x100U:0U)").replace(
        "m_address_pending=false;m_regs[0]=0;", "m_address_pending=false;m_regs[0]&=0x80;"
    )
    old = """        ep.cursor=u16(ep.cursor+2);
        return result;
    }
    static bool known"""
    new = """        ep.cursor=u16(ep.cursor+2);
        if(wr && (ep_index()&1) && ep.length_set && ep.cursor>=ep.length)ep.ready=true;
        if(!wr && !(ep_index()&1) && ep.cursor>=ep.length)ep.ready=false;
        return result;
    }
    static bool known"""
    assert header.count(old) == 1
    header = header.replace(old, new)
    (out / "neo_isp1763.h").write_text(header)
    d11 = (MAME / "src/mame/skeleton/alphasmart_usb.h").read_text()
    assert "ep = {}; address = enable = 0;" in d11
    d11 = d11.replace(
        "ep = {}; address = enable = 0;", "ep = {}; address = bus ? 0x80 : 0; enable = 0;"
    )
    (out / "alphasmart_usb.h").write_text(d11)
    shutil.copyfile(MAME / "src/mame/skeleton/alphasma3k.cpp", out / "alphasma3k.cpp")
    shutil.copyfile(
        MAME / "src/mame/skeleton/alphasmart_usb_socket.h", out / "alphasmart_usb_socket.h"
    )

    def Variable(makefile, expression):
        helper = out / "print.make"
        helper.write_text(
            ".PHONY: prototype_print\nprototype_print:\n\t@printf '%s\\n' '" + expression + "'\n"
        )
        return (
            subprocess.check_output(
                [
                    "make",
                    "--no-print-directory",
                    "-f",
                    makefile,
                    "-f",
                    str(helper),
                    "config=release64",
                    "prototype_print",
                ],
                cwd=PROJECT,
                text=True,
            )
            .strip()
            .splitlines()[-1]
        )

    flags = shlex.split(
        Variable("mame_alphasmartusb.make", "$(CXX) $(ALL_CXXFLAGS) $(FORCE_INCLUDE)")
    )
    flags += ["-I" + str(MAME / "src/mame/skeleton")]
    subprocess.run(
        [*flags, "-o", str(out / "alphasneo.o"), "-c", str(out / "alphasneo.cpp")],
        cwd=PROJECT,
        check=True,
    )
    originalArchive = (
        MAME / "build/linux_gcc/bin/x64/Release/mame_alphasmartusb/libmame_alphasmartusb.a"
    )
    archive = out / "libmame_alphasmartusb.a"
    shutil.copyfile(originalArchive, archive)
    subprocess.run(
        [*flags, "-o", str(out / "alphasma3k.o"), "-c", str(out / "alphasma3k.cpp")],
        cwd=PROJECT,
        check=True,
    )
    subprocess.run(
        ["ar", "r", str(archive), str(out / "alphasneo.o"), str(out / "alphasma3k.o")], check=True
    )
    link = shlex.split(Variable("alphasmartusb.make", "$(LINKCMD)"))
    link[link.index("-o") + 1] = str(out / "mame")
    link = [
        str(archive) if token.endswith("/mame_alphasmartusb/libmame_alphasmartusb.a") else token
        for token in link
    ]
    # Generated archives may predate incremental workspace object rebuilds.
    # Repack local copies with existing newer members to preserve their ABI.
    objects = {}
    for obj in (MAME / "build/linux_gcc/obj/x64/Release").rglob("*.o"):
        objects.setdefault(obj.name, []).append(obj)
    for index, token in enumerate(link):
        if not token.endswith(".a") or token == str(archive):
            continue
        originalPath = (PROJECT / token).resolve()
        if not originalPath.exists():
            continue
        members = subprocess.check_output(["ar", "t", str(originalPath)], text=True).splitlines()
        newer = [
            objects[n][0]
            for n in members
            if len(objects.get(n, [])) == 1
            and objects[n][0].stat().st_mtime > originalPath.stat().st_mtime
        ]
        if newer:
            copied = out / (originalPath.parent.name + "-" + originalPath.name)
            shutil.copyfile(originalPath, copied)
            subprocess.run(["ar", "r", str(copied), *map(str, newer)], check=True)
            link[index] = str(copied)
    # Flash devices were added after the generated project/archive membership.
    link.insert(
        link.index("-Wl,--start-group") + 1,
        str(MAME / "build/linux_gcc/obj/x64/Release/src/devices/machine/intelfsh.o"),
    )
    subprocess.run(link, cwd=PROJECT, check=True)
    (out / "adaptations.json").write_text(
        json.dumps(
            {
                "source": str(MAME),
                "adaptations": [
                    "D11 bus reset enables function at address zero",
                    "even-byte MMIO accesses mapped to low controller byte",
                    "MODE.VBUSSTAT sourced from physical cable state regardless of OTG_DISABLE",
                    "Neo DEVEN survives bus reset",
                    "Neo Buffer Length auto-validates TX and complete RX reads release buffer",
                ],
                "scope": "emulator-only prototype, no stock MAME file changed",
            },
            indent=2,
        )
        + "\n"
    )
    print(out / "mame")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("output", type=Path)
    a = p.parse_args()
    Build(a.output.resolve())

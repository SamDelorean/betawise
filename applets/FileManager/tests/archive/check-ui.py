#!/usr/bin/env python3
"""Production archive modals with native keys and independent display oracles."""

from pathlib import Path
import argparse
import contextlib
import json
import sys
import tempfile
import run

sys.path.insert(0, str(run.APP / "tests"))
sys.path.insert(0, str(run.ROOT / "tests/mame/asneo"))
from SmallListReference import Render
from screen_bitmap import compare


def References(rom, recipe, workspace):
    notice = lambda title, first, second: Render(
        rom, title, "Enter:confirm  Esc:cancel", [first, second]
    )
    setup = notice(
        "Install recovery?",
        "Permanent change. Back up files first.",
        "Battery 94% left. Keep power on",
    )
    record = Render(
        rom,
        "Archive: all applets",
        "Enter:restore R:unarc D:del L/R:page Esc",
        ["#1 Archive ac: Archive source  65539B *"],
        0,
    )
    deletion = notice(
        "Delete archive copy?", "Archive source", "Space is reclaimed by compaction"
    )
    if recipe == "full":
        return [Render(rom, "Out of space! Delete archived files.", "Any key:back",
                       ["Existing archive copies are retained", ""])]
    if recipe == "cancel":
        return [setup]
    if recipe == "compact":
        return [
            setup,
            notice(
                f"Reserve {workspace} KiB recovery workspace",
                "Manager erase/compact deletes backups",
                "Do not turn off or remove batteries",
            ),
            notice(
                "Compact applets and archive?",
                "Warm restart. Applets stay in place.",
                "Battery 94% left. Keep power on",
            ),
        ]
    if recipe == "backup":
        return [
            notice("Back up selected file?", "Archive source", "Keep the RAM copy"),
        ]
    return [
        record,
        notice("Replace RAM file?", "Archive source", "Old RAM copy is removed first"),
        record,
        notice("Replace RAM file?", "Archive source", "Old RAM copy is removed first"),
        record,
        deletion,
        record,
        deletion,
        Render(
            rom,
            "Archive: all applets",
            "Enter:restore R:unarc D:del L/R:page Esc",
            ["No archived files"],
        ),
    ]


parser = argparse.ArgumentParser()
parser.add_argument("--output", type=Path)
parser.add_argument("--model", choices=["as3000", "neo"])
args = parser.parse_args()
with (
    contextlib.nullcontext(str(args.output))
    if args.output
    else tempfile.TemporaryDirectory(prefix="fm-archive-ui-")
) as temporary:
    root = Path(temporary)
    root.mkdir(parents=True, exist_ok=True)
    for model in [args.model] if args.model else ["as3000", "neo"]:
        image = run.Build(root, platform=model)
        folder = root / model
        c, nor, before = run.Prepare(folder, model, image)
        for recipe, param in [
            ("cancel", 2),
            ("backup", 0),
            ("browse", 1),
            ("full", 3),
            ("compact", 2),
        ]:
            if model == "neo":
                refs = References(
                    (run.ROOT.parent / c["full"]).read_bytes(), recipe, 64
                )
                (folder / "ui-expected.lua").write_text(
                    "local uiExpected={"
                    + ",".join(
                        json.dumps(
                            "".join("1" if p == 0 else "0" for p in ref.getdata())
                        )
                        for ref in refs
                    )
                    + "}\n"
                )
                for i, ref in enumerate(refs, 1):
                    ref.save(folder / f"ui-reference-{i}.png")
            run.Execute(
                folder, c, image, request=0xF2, param=param, ui=recipe, compressed=True
            )
            if recipe == "cancel":
                assert nor.read_bytes() == before, "cancel changed NOR"
            elif recipe == "full":
                assert nor.read_bytes() == archived, "insufficient space changed NOR"
            elif recipe == "compact":
                after = run.CheckNOR(c, nor, before, image, True, compressed=True)
                start = c["target"] - 0x400000
                assert after[start:] == archived[start:], (
                    "cancelled compaction changed applet flash"
                )
            else:
                expected = bytearray(before)
                start = c["target"] - 0x400000 + len(image)
                end = start + run.RecordSize(True)
                after = nor.read_bytes()
                assert after[start : start + 4] == bytes.fromhex("c0ffeead")
                assert after[start + 31] == (127 if recipe == "browse" else 255)
                expected[start:end] = after[start:end]
                assert after == expected, (
                    "ordinary archive access changed unrelated flash"
                )
                if recipe == "browse":
                    archived = after
            if model == "neo":
                for i, ref in enumerate(refs, 1):
                    expected = folder / "expected.png"
                    ref.save(expected)
                    compare(
                        [folder / f"ui-{i}.lcd.json"],
                        expected,
                        folder / f"ui-{i}-check",
                    )
            print("PASS", model, "production archive UI", recipe, flush=True)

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
        "Archive setup (prototype)",
        "Changes recovery ROM permanently",
        "Interruption may stop normal boot",
    )
    record = Render(
        rom,
        "Archive: all applets",
        "Enter:restore R:unarc D:del L/R:page Esc",
        ["#1 Archive ac: Archive source  65539B *"],
        0,
    )
    deletion = notice("Delete archive copy?", "Archive source", "Space is reclaimed by compaction")
    if recipe == "cancel":
        return [setup]
    if recipe == "backup":
        return [
            setup,
            notice(
                f"Reserve {workspace} KiB recovery workspace",
                "Manager erase/compact deletes backups",
                "Do not turn off or remove batteries",
            ),
            notice("Back up selected file?", "Archive source", "Keep the RAM copy"),
        ]
    return [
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
    image = run.Build(root)
    for model in [args.model] if args.model else ["as3000", "neo"]:
        folder = root / model
        c, nor, before = run.Prepare(folder, model, image)
        for recipe, param in [("cancel", 0), ("backup", 0), ("browse", 1)]:
            if model == "neo":
                refs = References((run.ROOT.parent / c["full"]).read_bytes(), recipe, 192)
                (folder / "ui-expected.lua").write_text(
                    "local uiExpected={"
                    + ",".join(
                        json.dumps("".join("1" if p == 0 else "0" for p in ref.getdata()))
                        for ref in refs
                    )
                    + "}\n"
                )
                for i, ref in enumerate(refs, 1):
                    ref.save(folder / f"ui-reference-{i}.png")
            run.Execute(folder, c, image, request=0xF2, param=param, ui=recipe)
            if recipe == "cancel":
                assert nor.read_bytes() == before, "cancel changed NOR"
            else:
                run.CheckNOR(c, nor, before, image, recipe == "browse")
            if model == "neo":
                for i, ref in enumerate(refs, 1):
                    expected = folder / "expected.png"
                    ref.save(expected)
                    compare([folder / f"ui-{i}.lcd.json"], expected, folder / f"ui-{i}-check")
            print("PASS", model, "production archive UI", recipe, flush=True)

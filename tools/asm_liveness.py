"""Bounded assembly-only scratch-register proofs for PIC address transfers.

Borrow A0/A1 only after proving an unavoidable full overwrite before any
read on every inspected path. Calls, returns, opaque control flow and unknown
instructions stop the proof; no ABI argument/return liveness is assumed.
Never use a removable GOT-call target load as an overwrite: it may become BSR.
"""

import os
import re

REPORTS = {}

from instruction_facts import (
    REG,
    LABEL,
    BARE_REGISTER,
    CONDITION,
    PLAIN,
    operands,
    register_number,
    register_list,
    register_effect as effect,
)


def enabled():
    return (
        os.environ.get("OS3K_CLEANUP", "1") == "1"
        and os.environ.get("OS3K_ASM_LIVENESS", "1") == "1"
    )


def context(assembly):
    from assembly_analysis import analyze

    facts = analyze(assembly)
    return facts.lines, facts.inline, facts.scopes, facts.labels


def prove(assembly, sites, start, register, cfg=True, limit=64, jumps=4):
    from assembly_analysis import register_dead

    return register_dead(assembly, sites, start, register, cfg, limit, jumps)


def transform(record, assembly, disabled):
    """Inspect the fixed-up code, then apply all independent proofs together.

    In particular, direct BSRs are barriers and retained GOT call loads remain
    visible as full overwrites. Added scratch definitions never justify another
    replacement, since every proof sees the same immutable input assembly.
    """
    if not enabled():
        return assembly
    lines, _, _, labels = context(assembly)
    allowed = record.get("asm_allowed", [])
    cfg = os.environ.get("OS3K_ASM_CFG", "1") == "1"
    edits = {}
    details = []
    for site in record["sites"]:
        destination = site["register"].strip()
        if (
            site["label"] in disabled
            or site.get("kind") != "address"
            or destination == "-(%sp)"
            or re.fullmatch(r"%(?:a[0-7]|sp|fp)", destination)
        ):
            continue
        label = labels.get(site["label"])
        if label is None or label + 3 >= len(lines):
            continue
        pea = re.fullmatch(r"\s*pea\s+(.+)", lines[label + 1])
        relocation = re.fullmatch(
            r"\s*\.reloc\s+\.-2,R_68K_(?:PC16|16),.+", lines[label + 2]
        )
        move = re.fullmatch(r"\s*move\.l\s+\(%sp\)\+,(.+)", lines[label + 3])
        if not pea or not relocation or not move:
            continue
        destination = move[1].strip()
        row = {"label": site["label"], "scratch": None, "proof": {}}
        for register in ["%a0", "%a1"]:
            if re.search(r"%[A-Z]", destination) or BARE_REGISTER.search(destination):
                row["proof"][register] = "unsupported-register-spelling"
                continue
            if register not in allowed:
                row["proof"][register] = "fixed-or-missing-metadata"
                continue
            if register in REG.findall(destination):
                row["proof"][register] = "destination-use"
                continue
            ok, reason = prove(assembly, [], label + 3, register, cfg=cfg)
            # Original RTL facts remain valid for these caller-clobbered
            # registers: address fixups preserve their definitions, BSR removes
            # a target definition AND its use, and A5 cleanup changes only SP/A5.
            # New scratch choices all see the same immutable input.
            hint = site.get("rtl", {})
            if (
                not ok
                and os.environ.get("OS3K_RTL_HINTS", "1") == "1"
                and register_number(register) in hint.get("free", [])
            ):
                ok, reason = True, "rtl-free"
            row["proof"][register] = reason
            if ok:
                edits[label + 1] = "\tlea " + pea[1] + "," + register
                edits[label + 3] = "\tmove.l " + register + "," + destination
                row["scratch"] = register
                break
        details.append(row)
    REPORTS[record["object"]] = details
    return "\n".join(edits.get(i, line) for i, line in enumerate(lines)) + "\n"


def live_stats(records, disabled, image):
    if not enabled():
        return {
            "enabled": False,
            "CFG": os.environ.get("OS3K_ASM_CFG", "1") == "1",
            "stack_pairs_replaced": 0,
            "sites": [],
        }
    sites = {
        s["label"]: s
        for r, _, _ in records
        for s in REPORTS.get(r["object"], [])
        if s["label"] in image.values and s["label"] not in disabled
    }
    return {
        "enabled": enabled(),
        "CFG": os.environ.get("OS3K_ASM_CFG", "1") == "1",
        "stack_pairs_replaced": sum(s["scratch"] is not None for s in sites.values()),
        "sites": list(sites.values()),
    }

"""Cleanup adapter-generated address sequences after scratch substitution.

Keep stores and data-register copies. Forward only an adjacent full-width
reload into an address register. Memory folding reuses the bounded operand
proof and the original site's checked relocation/GOT fallback. A single final
TST sweep masks every candidate helper, preventing circular flag proofs.
"""

import os
import re
import asm_liveness as live
import assembly_analysis as analysis
import operand_folding
import flag_cleanup

REPORTS = {}
TST_MARK = "| __bw_generated_tst "


def enabled():
    return (
        os.environ.get("OS3K_CLEANUP", "1") == "1"
        and os.environ.get("OS3K_POST_CLEANUP", "1") == "1"
    )


def nodes(record, text):
    facts = analysis.analyze(text)
    sites = {s["label"]: s for s in record["sites"]}
    result = []
    boundary = True
    owner = None
    for i, raw in enumerate(facts.lines):
        line = raw.strip()
        if i in facts.inline or i not in facts.scopes:
            boundary = True
            owner = None
            continue
        if not line or line.startswith("|"):
            continue
        if line.endswith(":"):
            name = line[:-1]
            if name in sites:
                owner = name
            elif re.fullmatch(r"__bw_a5_[0-9a-f]{24}", name):
                pass
            else:
                boundary = True
                owner = None
            continue
        if re.fullmatch(r"\.(?:globl|hidden) __bw_(?:call_\w+|a5_[0-9a-f]{24})", line):
            continue
        if (
            line.startswith((".reloc ", ".set "))
            and live.effect(line, "%a0") == "preserve"
        ):
            if result and line.startswith(".reloc .-2,"):
                result[-1]["reloc"] = (i, line)
            continue
        match = re.fullmatch(r"([a-z][a-z0-9]*(?:\.[bwl])?)(?:\s+(.+))?", line)
        if not match:
            boundary = True
            owner = None
            continue
        args = live.operands(match[2]) if match[2] else []
        if args is None:
            boundary = True
            owner = None
            continue
        result.append(
            dict(
                line=i,
                text=line,
                op=match[1],
                args=args,
                boundary=boundary,
                owner=owner,
                scope=facts.scopes[i],
            )
        )
        boundary = False
        owner = None
    return result


def material(node, sites, disabled):
    site = sites.get(node["owner"])
    if (
        not site
        or site["label"] in disabled
        or site.get("kind") != "address"
        or node["op"] not in {"lea", "pea"}
        or "reloc" not in node
    ):
        return None
    if node["args"][0] not in {"(0:w,%a5)", "(0:w,%pc)"}:
        return None
    return site


def forward(record, text, disabled, details):
    code = nodes(record, text)
    lines = text.splitlines()
    edits = {}
    sites = {s["label"]: s for s in record["sites"]}
    for i, node in enumerate(code[:-2]):
        site = material(node, sites, disabled)
        if not site or node["op"] != "lea":
            continue
        store, load = code[i + 1 : i + 3]
        if (
            store["boundary"]
            or load["boundary"]
            or node["scope"] != store["scope"]
            or node["scope"] != load["scope"]
            or store["op"] != "move.l"
            or load["op"] not in {"move.l", "movea.l"}
            or len(store["args"]) != 2
            or len(load["args"]) != 2
        ):
            continue
        source = node["args"][1]
        slot = store["args"][1]
        dest = load["args"][1]
        if (
            store["args"][0] != source
            or load["args"][0] != slot
            or not re.fullmatch(r"%a[0-6]", dest)
        ):
            continue
        stack = re.fullmatch(r"(-?\d+)?\(%(sp|fp)\)", slot)
        data = re.fullmatch(r"%d[0-7]", slot)
        if not stack and not data:
            continue
        if stack:
            displacement = int(stack[1] or 0)
            if stack[2] == "sp" and displacement < 0:
                continue
            if stack[2] == "fp" and not any(
                re.fullmatch(r"\s*link(?:\.w)? %fp,#-?\d+", s)
                for s in lines[node["scope"][0] : node["line"]]
            ):
                continue
            size = 4 if displacement else 2
        else:
            size = 2
        saving = size if source == dest else size - 2
        if saving <= 0:
            continue
        edits[load["line"]] = (
            "" if source == dest else "\tmove.l " + source + "," + dest
        )
        details.append(
            dict(
                label=site["label"],
                kind="stack-reload" if stack else "register-copy",
                bytes=saving,
            )
        )
    return "\n".join(edits.get(i, line) for i, line in enumerate(lines)) + "\n"


def fold_memory(record, text, disabled, details):
    if not operand_folding.enabled():
        return text
    sites = {s["label"]: s for s in record["sites"]}
    # Every accepted rewrite consumes one generated LEA. Fresh analysis after
    # each edit gives a finite worklist without carrying stale register facts.
    for _ in range(len(sites)):
        code = nodes(record, text)
        edit = None
        offsets = []
        offset = 0
        for line in text.splitlines():
            offsets.append(offset)
            offset += len(line) + 1
        for i, node in enumerate(code):
            site = material(node, sites, disabled)
            if not site or node["op"] != "lea":
                continue
            reg = node["args"][1]
            if not re.fullmatch(r"%a[0-46]", reg):
                continue
            for use in code[i + 1 : i + 17]:
                if use["boundary"] or use["scope"] != node["scope"]:
                    break
                candidate = operand_folding.candidate(
                    text, operand_folding.Use(offsets[use["line"]] - 1, reg), {}, text
                )
                rom = node["args"][0] == "(0:w,%pc)"
                if candidate and (not rom or candidate["pc"]):
                    edit = (node, use, site, candidate, rom)
                    break
                if (
                    analysis.analyze(text).register_effect(use["text"], reg)
                    != "preserve"
                ):
                    break
            if edit:
                break
        if not edit:
            break
        node, use, site, fold, rom = edit
        replacement = operand_folding.render(dict(site, fold=fold), rom)
        lines = text.splitlines()
        lines[node["line"]] = ""
        lines[node["reloc"][0]] = ""
        lines[use["line"]] = replacement
        text = "\n".join(lines) + "\n"
        details.append(
            dict(
                label=site["label"],
                kind="memory-fold",
                bytes=-operand_folding.delta(dict(fold=fold)),
                field=fold["field"],
            )
        )
    return text


def remove_tst(record, text, disabled, details):
    if not flag_cleanup.enabled():
        return text
    facts = analysis.analyze(text)
    lines = facts.lines
    allowed = {s["label"] for s in record["sites"] if s["label"] not in disabled}
    candidates = {}
    for i, line in enumerate(lines[:-1]):
        label = line.strip().removeprefix(TST_MARK)
        if (
            line.strip().startswith(TST_MARK)
            and label in allowed
            and lines[i + 1].strip() == "tst.l (%sp)"
            and i + 1 in facts.scopes
            and i not in facts.inline
        ):
            candidates[i + 1] = label
    if not candidates:
        return text
    proof = list(lines)
    for i, line in enumerate(lines):
        if i in candidates:
            proof[i] = "\tnop"
        elif (
            line.strip().startswith((".reloc ", ".set "))
            and live.effect(line, "%a0") == "preserve"
        ):
            proof[i] = ""
    results = analysis.flags_dead(
        dict(assembly="\n".join(proof), sites=[]),
        calls=True,
        cfg=True,
        arithmetic=True,
        limit=64,
        jumps=4,
        query_lines=tuple(candidates),
    )
    removed = {i for i, (ok, _) in results.items() if ok}
    for i in sorted(removed):
        details.append(dict(label=candidates[i], kind="TST", bytes=2))
    return (
        "\n".join("" if i in removed else line for i, line in enumerate(lines)) + "\n"
    )


def transform(record, text, disabled):
    details = []
    if enabled():
        text = forward(record, text, disabled, details)
        text = fold_memory(record, text, disabled, details)
        text = remove_tst(record, text, disabled, details)
    REPORTS[record["object"]] = details
    # This is internal provenance, not assembler input: GCC invokes m68k gas
    # with --bitwise-or, where a standalone | is not a comment delimiter.
    markers = {TST_MARK + s["label"] for s in record["sites"]}
    return (
        "\n".join(line for line in text.splitlines() if line.strip() not in markers)
        + "\n"
    )


def stats(records, disabled, image):
    rows = [
        s
        for r, _, _ in records
        for s in REPORTS.get(r["object"], [])
        if s["label"] in image.values and s["label"] not in disabled
    ]
    return dict(
        enabled=enabled(),
        instruction_bytes_removed=sum(s["bytes"] for s in rows),
        sites=rows,
    )

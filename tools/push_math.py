"""Fold address arithmetic into a pushed stack argument."""

import os
import re
import asm_liveness
import bounded_flags


def enabled():
    return (
        os.environ.get("OS3K_CLEANUP", "1") == "1"
        and os.environ.get("OS3K_FOLD", "1") == "1"
    )


def candidate(assembly, match, hints, proof_assembly):
    operation, register = match[1], match[3]
    if operation != "add" or not register.startswith("%d"):
        return None
    first = assembly.count("\n", 0, match.start())
    following = assembly[match.end() + 1 :].split("\n", 1)[0]
    transfer = re.fullmatch(
        r"\tmove\.l " + re.escape(register) + r",(-\(%sp\))", following
    )
    if not transfer:
        return None
    proof = hints.get(first + 1, {})
    dead, _ = asm_liveness.prove(proof_assembly, [], first + 1, register)
    if not dead and (
        os.environ.get("OS3K_RTL_HINTS", "1") != "1"
        or not proof
        or proof["after"] & (1 << asm_liveness.register_number(register))
    ):
        return None
    lines = assembly.splitlines()
    lines[first + 1] = "__PUSH_FLAGS__"
    record = {
        "assembly": "\n".join(lines),
        "sites": [
            {
                "token": "__PUSH_FLAGS__",
                "label": "push_math",
                "kind": "address",
                "register": "-(%sp)",
            }
        ],
    }
    flags, _ = bounded_flags.prove(
        record, calls=True, cfg=True, arithmetic=True, limit=32, jumps=4
    )["push_math"]
    if not flags:
        return None
    return {"end": match.end() + 1 + len(following)}

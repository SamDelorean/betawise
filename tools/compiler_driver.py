"""Capture optional RTL and compile canonical PIC objects and records."""

import hashlib
import json
import os
from pathlib import Path
import sys


def digest(data):
    return hashlib.sha256(data).hexdigest()


def compile_source(args, *, cc, registry, make_record, compile_record, run):
    sources = [a for a in args if a.endswith(".c")]
    if (
        "-c" not in args
        or "-o" not in args
        or len(sources) != 1
        or "-msep-data" not in args
    ):
        return run([cc, *args]).returncode
    output = Path(args[args.index("-o") + 1])
    asm = Path(str(output) + ".original.s")
    command = args.copy()
    command[command.index("-c")] = "-S"
    command[command.index("-o") + 1] = str(asm)
    use_rtl = os.environ.get("OS3K_RTL_HINTS", "1") == "1"
    dump = Path(str(asm) + ".rtl")
    if use_rtl:
        dump.unlink(missing_ok=True)
        command += ["-dP", "-fdump-rtl-final=" + str(dump)]
    result = run([cc, *command])
    if result.returncode and use_rtl:
        # Dump options are optional on other stock toolchains.
        command = command[:-2]
        result = run([cc, *command])
        use_rtl = False
    if result.returncode:
        return result.returncode
    allowed = [
        "%" + name
        for name in ["a0", "a1"]
        if "-ffixed-" + name not in args and "-fcall-saved-" + name not in args
    ]
    # Registry keys are object hashes. Keep availability in the nonloaded
    # comment section so identical code with different register restrictions
    # cannot overwrite each other's metadata. This adds no packaged bytes.
    source = asm.read_text()
    hints, stats = {}, {}
    if use_rtl:
        import rtl_hints

        source, mapping = rtl_hints.strip_debug(source)
        identity = run([cc, "-dumpfullversion"], capture_output=True, text=True)
        version = identity.stdout.strip() if identity.returncode == 0 else ""
        # The textual reader is qualified against GCC 12's m68k RTL dialect.
        # Other versions retain ordinary assembly proofs until qualified.
        stats = {"version": version, "status": "unqualified-version"}
        if version.startswith("12.") and dump.exists():
            try:
                hints, stats = rtl_hints.analyze(dump.read_text(), source, mapping)
            except (
                rtl_hints.Unsupported,
                ValueError,
                IndexError,
                KeyError,
                TypeError,
                RecursionError,
            ) as error:
                stats = {"rejected": str(error)}
    canonical_source = source
    source += '\n.ident "OS3K scratch registers: ' + ",".join(allowed) + '"\n'
    record = make_record(source, output, hints)
    record["rtl_stats"] = stats
    record["asm_allowed"] = allowed
    if not record["sites"]:
        # Keep explicit language and LTO modes on the original driver path.
        if any(a.startswith(("-x", "-flto", "-save-temps")) for a in args):
            return run([cc, *args]).returncode
        asm.write_text(canonical_source)
        assemble = args.copy()
        assemble[assemble.index(sources[0])] = str(asm)
        return run([cc, *assemble]).returncode
    # Compile with original GOT references. Each final link gets its own optimized
    # objects, so different applets sharing an archive can make different choices.
    disabled = {s["label"] for s in record["sites"]}
    result = compile_record(record, output, disabled)
    if result.returncode:
        sys.stderr.write(result.stderr)
        return result.returncode
    registry.mkdir(exist_ok=True)
    path = registry / (digest(output.read_bytes()) + ".json")
    path.write_text(json.dumps(record))
    return 0

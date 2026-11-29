"""Identify the driver and actual assembler used by the object cache."""

import hashlib
import json
from functools import lru_cache
from pathlib import Path
import shutil
import subprocess


def executable_identity(command):
    path = Path(shutil.which(command) or command).resolve()
    return {
        "path": str(path),
        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        "version": subprocess.check_output([str(path), "--version"], text=True),
    }


@lru_cache(maxsize=8)
def assembler_identity(cc):
    assembler = subprocess.check_output([cc, "-print-prog-name=as"], text=True).strip()
    return json.dumps(
        {
            "driver": executable_identity(cc),
            "assembler": executable_identity(assembler),
            "options": ["-m68000", "-c"],
        },
        sort_keys=True,
    )

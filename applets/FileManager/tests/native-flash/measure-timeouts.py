#!/usr/bin/env python3
"""Measure native polling budgets using MAME emulated time, not wall time."""

import concurrent.futures
from pathlib import Path
import tempfile
from run import Build, Run, fixture

with tempfile.TemporaryDirectory(prefix="fm-native-timing-") as temp:
    out = Path(temp)
    build = Build(out)

    def Model(model):
        for case in ("program-timeout", "erase-stuck"):
            Run(out, model, case, build, fixture.WS / "mame/mame", timing=True)

    with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
        results = [pool.submit(Model, model) for model in fixture.MODELS]
        for result in results:
            result.result()

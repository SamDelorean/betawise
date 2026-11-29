"""Fixed-order layout predictor. A checked final link remains authoritative.

The discovery link resolves archives/GC and classifies address spaces. Python
models candidate instruction-size changes and iterates fallback decisions without tools.
A margin covers small unmodelled assembler/alignment changes; failed predictions
are never shipped and return control to the established iterative adapter.
"""

import bisect
from elf_reader import R_68K_GOT16O
import time
from layout_model import read_model, rom_sites, overflowing


def predict(elf, records, margin=128, rom_addresses=True):
    started = time.perf_counter()
    model = read_model(elf, records, got_kinds={R_68K_GOT16O})
    sites, addresses = model["sites"], model["addresses"]
    ram, rom = model["ram"], rom_sites(model, rom_addresses)
    enabled = ram | rom
    ordered = sorted(addresses, key=addresses.get)
    positions = [addresses[label] for label in ordered]
    deltas = model["deltas"]
    rounds = 0
    while True:
        rounds += 1
        prefix = [0]
        for label in ordered:
            prefix.append(prefix[-1] + (deltas[label] if label in enabled else 0))

        def moved(address):
            return address + prefix[bisect.bisect_left(positions, address)]

        bad = overflowing(model, enabled, rom, moved, margin)
        if not bad:
            break
        enabled -= bad
        if rounds > len(rom) + 1:
            raise RuntimeError("Nonmonotonic prediction")
    return (
        set(sites) - enabled,
        rom & enabled,
        {
            "internal_iterations": rounds,
            "margin": margin,
            "live_sites": len(addresses),
            "predicted_direct": len(enabled),
            "predicted_ram_direct": len(ram),
            "prediction_seconds": time.perf_counter() - started,
        },
    )

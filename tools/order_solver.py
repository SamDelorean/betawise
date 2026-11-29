"""Bounded object-order evaluation from one resolved discovery ELF.

This is an approximate placement model, not a replacement for GNU ld. Actual
ranges, selected symbol providers and relocation-table size must be checked.
"""

import bisect
from elf_reader import Image, GOT_OFFSETS
import time
import object_order
from layout_model import read_model, rom_sites, overflowing


def evaluate(model, state, order, margin=128, rom_addresses=True, projection=False):
    groups = [g for g in state["groups"] if g["size"]]
    by_id = {g["id"]: g for g in groups}
    bulk = [g["id"] for g in groups if g["bulk"]]
    order = [k for k in order if k in by_id and k not in bulk]
    order += [g["id"] for g in groups if g["id"] not in order and not g["bulk"]]
    order += bulk
    intervals = sorted((g["start"], g["end"], g["id"]) for g in groups)
    starts = [g[0] for g in intervals]

    def owner(address):
        i = bisect.bisect_right(starts, address) - 1
        return intervals[i][2] if i >= 0 and address < intervals[i][1] else None

    lo, hi = min(starts), max(g[1] for g in intervals)
    events = {k: [] for k in by_id}
    for label, address in model["addresses"].items():
        key = owner(address)
        if key:
            events[key].append((address, label))
    for key in events:
        events[key].sort()
    positions = {k: [a for a, _ in events[k]] for k in events}
    rom = rom_sites(model, rom_addresses)
    enabled = model["ram"] | rom
    rounds = 0
    while True:
        rounds += 1
        prefix = {}
        bases = {}
        cursor = lo
        for key in order:
            p = [0]
            for _, label in events[key]:
                p.append(p[-1] + (model["deltas"][label] if label in enabled else 0))
            prefix[key] = p
            bases[key] = cursor
            cursor += by_id[key]["size"] + p[-1]

        def moved(address):
            key = owner(address)
            if key:
                return (
                    bases[key]
                    + address
                    - by_id[key]["start"]
                    + prefix[key][bisect.bisect_left(positions[key], address)]
                )
            if address >= hi:
                return address + cursor - hi
            return address

        bad = overflowing(model, enabled, rom, moved, margin)
        if not bad:
            break
        enabled -= bad
        if rounds > len(rom) + 1:
            raise RuntimeError("Nonmonotonic order evaluation")
    slots = sum(
        any(label is None or label not in enabled for label in users)
        for users in model["slots"].values()
    )
    oldgot = model["values"]["__os3k_got_size"]
    # Account for GOT entries without a visible GOT relocation. Do not assume
    # a smaller count if the discovery ELF does not support our slot model.
    residual = max(0, oldgot // 4 - 3 - len(model["slots"])) if oldgot else 0
    got = 4 * (3 + slots + residual) if slots + residual else 0
    ram = model["values"]["__os3k_ram_size"] - oldgot + got
    rom_size = model["values"]["__os3k_rom_size"] - oldgot + got + cursor - hi
    result = dict(
        order=order,
        disabled=set(model["sites"]) - enabled,
        rom_labels=enabled & rom,
        sizes={"ram": ram, "rom": rom_size, "got": got},
        iterations=rounds,
        direct=len(enabled),
    )
    if projection:
        result["moved"] = moved
        result["groups"] = [
            dict(
                by_id[key],
                start=bases[key],
                end=bases[key] + by_id[key]["size"] + prefix[key][-1],
                size=by_id[key]["size"] + prefix[key][-1],
            )
            for key in order
        ]
    return result


def choose(elf, records, state, seed=None, margin=128, rom_addresses=True):
    start = time.perf_counter()
    if not any(group["size"] for group in state["groups"]):
        import fast_layout

        disabled, rom, report = fast_layout.predict(elf, records, margin, rom_addresses)
        report.update(selected_order="fixed-entry", internal_order_candidates=[])
        return disabled, rom, state["order"], report
    model = read_model(elf, records)
    candidates = [("discovery", state["order"]), ("input", [])]
    if seed is not None:
        candidates.append(("saved-seed", seed))
    candidates += object_order.candidate_orders(state)
    evaluated = []
    seen = set()
    for name, order in candidates:
        r = evaluate(model, state, order, margin, rom_addresses)
        signature = tuple(r["order"])
        if signature in seen:
            continue
        seen.add(signature)
        r["name"] = name
        evaluated.append(r)
    winner = min(
        enumerate(evaluated),
        key=lambda p: (p[1]["sizes"]["ram"], p[1]["sizes"]["rom"], p[0]),
    )[1]
    report = {
        "internal_order_candidates": [
            {
                "name": r["name"],
                "order": r["order"],
                "sizes": r["sizes"],
                "iterations": r["iterations"],
            }
            for r in evaluated
        ],
        "selected_order": winner["name"],
        "prediction_seconds": time.perf_counter() - start,
        "predicted_sizes": winner["sizes"],
        "internal_iterations": winner["iterations"],
        "margin": margin,
        "predicted_direct": winner["direct"],
        "live_sites": len(model["addresses"]),
    }
    return winner["disabled"], winner["rom_labels"], winner["order"], report


def project(elf, records, state, order, margin=128, rom_addresses=True):
    """Predict remaining GOT references/boundaries without another linker call.

    The global ROM shift from GOT/table sizing cancels from branch distances.
    Unknown cleanup/alignment drift is covered by the island planning margin,
    with a checked final link and a plain-PIC retry on any failed prediction.
    """
    from types import SimpleNamespace

    image = Image(elf)
    if not any(g["size"] for g in state["groups"]):
        return image, state
    model = read_model(image, records)
    placement = evaluate(model, state, order, margin, rom_addresses, projection=True)
    moved = placement["moved"]
    values = dict(image.values)
    values.update({name: moved(value) for name, value in model["addresses"].items()})
    places = {value + 2: name for name, value in model["addresses"].items()}
    relocations = []
    for rel in image.relocations:
        if rel.kind not in GOT_OFFSETS:
            continue
        label = places.get(rel.offset)
        if label is not None and label not in placement["disabled"]:
            continue  # Already-direct users do not retain a GOT slot.
        target = (
            moved(rel.target)
            if image.sections.get(rel.symbol.section) == ".rom"
            else rel.target
        )
        relocations.append(
            SimpleNamespace(
                kind=rel.kind,
                symbol=rel.symbol,
                addend=rel.addend,
                target=target,
                offset=values[label] + 2 if label is not None else moved(rel.offset),
            )
        )
    direct_ranges = [
        dict(
            label=label,
            source=moved(model["addresses"][label]) + 2,
            target=moved(model["targets"][label]),
        )
        for label in placement["rom_labels"]
    ]
    projected = SimpleNamespace(
        values=values,
        sections=image.sections,
        relocations=relocations,
        direct_ranges=direct_ranges,
    )
    return projected, dict(state, groups=placement["groups"], order=placement["order"])

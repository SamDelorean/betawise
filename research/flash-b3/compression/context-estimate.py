#!/usr/bin/env python3
"""Host-only model sizing; not an embedded order-1 codec or speed measurement."""

import argparse
from collections import Counter, defaultdict
import heapq
import importlib.util
import json
import math
from pathlib import Path

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("evaluation", HERE / "evaluate-codecs.py")
evaluation = importlib.util.module_from_spec(spec)
spec.loader.exec_module(evaluation)


def Bits(counts):
    heap = list(counts.values())
    if len(heap) == 1:
        return heap[0]
    heapq.heapify(heap)
    total = 0
    while len(heap) > 1:
        size = heapq.heappop(heap) + heapq.heappop(heap)
        total += size
        heapq.heappush(heap, size)
    return total


def Entropy(counts):
    total = sum(counts.values())
    return sum(n * math.log2(total / n) for n in counts.values())


def Class(byte):
    if byte in b" \r\n\t":
        return 0
    if 65 <= byte <= 90 or 97 <= byte <= 122:
        return 1
    if 48 <= byte <= 57:
        return 2
    return 3


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("corpus", type=Path)
    args = parser.parse_args()
    for name, data in evaluation.Samples(args.corpus).items():
        if name not in ["alice", "pride", "frankenstein", "sherlock", "federalist"]:
            continue
        order0 = Counter(data)
        order1 = defaultdict(Counter)
        classes = defaultdict(Counter)
        previous = 32
        for i, byte in enumerate(data):
            classes[Class(previous)][byte] += 1
            if i:
                order1[previous][byte] += 1
            previous = byte
        transitions = sum(len(c) for c in order1.values())
        print(
            json.dumps(
                dict(
                    sample=name,
                    input=len(data),
                    order0_packed_bytes=128 + (Bits(order0) + 7) // 8,
                    order1_sparse_bytes=1
                    + 2 * len(order1)
                    + 2 * transitions
                    + (sum(Bits(c) for c in order1.values()) + 7) // 8,
                    four_class_packed_bytes=128 * len(classes)
                    + (sum(Bits(c) for c in classes.values()) + 7) // 8,
                    order0_entropy_bits_per_byte=Entropy(order0) / len(data),
                    order1_entropy_bits_per_byte=(8 + sum(Entropy(c) for c in order1.values()))
                    / len(data),
                    contexts=len(order1),
                    transitions=transitions,
                )
            )
        )


if __name__ == "__main__":
    Main()

#!/usr/bin/env python3
"""Update a compiler or link stamp only when its complete inputs change."""

import argparse
import os
from pathlib import Path
from build_modes import signature, update


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", choices=("compile", "link"))
    parser.add_argument("path", type=Path)
    args = parser.parse_args()
    update(
        args.path, signature(args.stage, Path(__file__).resolve().parent, os.environ)
    )


if __name__ == "__main__":
    main()

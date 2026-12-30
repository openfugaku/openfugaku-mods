#!/usr/bin/env python3
"""Write one translation-unit wrapper per pinned upstream source.

The mod builder stages a library directory rather than arbitrary paths outside
it. A wrapper keeps each upstream source in its own translation unit while the
submodule trees stay untouched.
"""

import argparse
from pathlib import Path


SOURCE_DIRECTORY = Path(__file__).resolve().parents[4] / "repos/mbedtls/library"


def wrappers():
    return [("mbedtls__" + source.name, source) for source in sorted(SOURCE_DIRECTORY.glob("*.c"))]


def plan(target, selection):
    from decomp.tools.mod_ninja_assets import GeneratorPlan

    sources = wrappers()
    return GeneratorPlan(tuple(name for name, _ in sources),
                         inputs=tuple(source for _, source in sources),
                         member_directories=(SOURCE_DIRECTORY,))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)
    for name, source in wrappers():
        (args.out / name).write_text(f'#include "{source.name}"\n')


if __name__ == "__main__":
    main()

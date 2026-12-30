#!/usr/bin/env python3
"""Write translation-unit wrappers for the pinned HTTP dependencies."""

import argparse
from pathlib import Path


SOURCES = (
    ("corehttp", "source", ("core_http_client.c",)),
    ("llhttp", "src", ("api.c", "http.c", "llhttp.c")),
)


def wrappers():
    repositories = Path(__file__).resolve().parents[4] / "repos"
    for repository, directory, names in SOURCES:
        for name in names:
            yield f"{repository}__{name}", repositories / repository / directory / name


def plan(target, selection):
    from decomp.tools.mod_ninja_assets import GeneratorPlan

    names, inputs = zip(*wrappers())
    return GeneratorPlan(names, inputs)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)
    for name, source in wrappers():
        if not source.is_file():
            raise SystemExit(f"missing pinned source: {source}")
        (args.out / name).write_text(f'#include "{source.name}"\n')


if __name__ == "__main__":
    main()

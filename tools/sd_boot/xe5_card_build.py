"""Build an X-E5 SD card bundle at the top of the load window and pack it, in one command.

    .venv/bin/python -m tools.sd_boot.xe5_card_build --mod halation [--mod ...] \
        out/firmware/xe5-112/FFDB/XE5MOD.BIN

The load window lies in stock's page-table pool, which stock hands out from the
bottom, and the SD card loader's guard takes its threshold from the image's
first pool page (tools/sd_boot/xe5_card_loader/README.md). The packer therefore
takes an image only at its top placement (tools/sd_boot/xe5_mod_bundle.py).
AArch64 runtime images are not relocatable and their size is known only after
a build, so this command builds twice: once over the whole window to learn the
size, then at the region that ends the image at the window's end. It refuses a
second build whose size moved its top placement (veneers), rather than pack an
image below the top. Ninja owns both builds and their output directories.
"""

import argparse
from collections.abc import Callable, Sequence
from dataclasses import replace
from pathlib import Path

from decomp.tools import mod_ninja
from tools.sd_boot.xe5_mod_bundle import DEFAULT_TARGET, load_window, loader_note, pack, record_count, top_region


def build_top(mods: Sequence[str], *, target: str = DEFAULT_TARGET, nonce: int | None = None,
              builder: Callable[[mod_ninja.Request], Path] = mod_ninja.build,
              **request_fields) -> tuple[Path, bytes]:
    """Size the image, link it at the top of the window and return the final build and bundle.

    `request_fields` are further `mod_ninja.Request` fields (a bundle build's `require_all`,
    `build_mode`, `options` and `in_place`)."""
    if not mods:
        raise ValueError("Name at least one mod")
    window = load_window(target)
    request = mod_ninja.Request(tuple(mods), mode="runtime", target=target, nonce=nonce,
                                region=(window.first, window.end - window.first), **request_fields)
    region = top_region(builder(request))
    final = builder(replace(request, region=region))
    if top_region(final) != region:
        raise ValueError(f"The build at {region[0]:#x} changed size and its top placement moved")
    return final, pack(final)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--mod", action="append", default=[], required=True, help="mod name (repeatable)")
    parser.add_argument("--target", default=DEFAULT_TARGET)
    parser.add_argument("--nonce", type=lambda value: int(value, 0), help="runtime lease nonce (mod.py --nonce)")
    parser.add_argument("output", type=Path, help="the bundle file to write")
    args = parser.parse_args()
    try:
        build, data = build_top(args.mod, target=args.target, nonce=args.nonce)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(data)
    except (OSError, ValueError, KeyError, TypeError) as exc:
        parser.exit(1, f"{parser.prog}: {exc}\n")
    address, size = top_region(build)
    print(f"build {build}")
    print(f"region {address:#x}:{size:#x}")
    print(f"bundle {args.output} {len(data)} bytes, {record_count(data)} hook records")
    if note := loader_note(data):
        print(note)


if __name__ == "__main__":
    main()

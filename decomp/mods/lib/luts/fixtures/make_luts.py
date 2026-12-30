"""Synthetic FUJIMOD/LUTS card tree for the LUT catalog and picker tests.

No Fujifilm, Kodak or other third-party LUT data is used: every table is a
deterministic ramp, and every name is invented. The prepared pairs use the
card-film formats (a film document and its FML1 companion of 17^3 RGBA8
nodes, `decomp/mods/lib/film-tables/README.md`), with the document bytes the
companion's `film_crc` binds.

The prepared documents carry the newer still modes where the tree exercises
them: `still-n` (three channel curves over one companion) and `hardware` (the
whole recipe in the document, so no companion is needed). Their matrix and
curves use the engine's native geometry (nine width exponents, 28 rising u14
points); `live` is the optional REC fit.

Catalog order: files directly in FUJIMOD/LUTS first (group ""), then group
folders by folder name, inside a group by display name (case-insensitive).

    python make_luts.py OUTDIR [--json]

`tree()` returns the FAT-relative path -> bytes mapping the tests hand to the
emulator's preboot card files; `write(directory)` also writes them under
`directory`; `expected()` is the catalog order with every field a test checks.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import struct
import sys
import zlib

NODES = 17 ** 3
BLOB_BYTES = 16 + NODES * 4
ROOT = "FUJIMOD/LUTS"

# The engine's native still geometry: nine width exponents and 28 u14 points
# per channel, with one Q10 3x3 matrix.
WIDTHS = [2, 2, 3, 4, 5, 5, 5, 6, 6]
MATRIX = [1024, 0, 0, 0, 1024, 0, 0, 0, 1024]

STATUS = {
    "READY": 0, "NOT_PREPARED": 1, "INPUT_NEEDED": 2,
    "BROKEN_1D": 3, "BROKEN_SIZE": 4, "BROKEN_UNREADABLE": 5,
}


def nodes() -> bytes:
    """A synthetic red-fastest RGBA8 ramp, the same bytes on every run."""
    words = bytearray()
    for index in range(NODES):
        red = index & 0xFF
        green = (index >> 4) & 0xFF
        blue = (index >> 8) & 0xFF
        words += struct.pack("<I", red | green << 8 | blue << 16)
    return bytes(words)


def curve_points(shift=0) -> list[int]:
    """28 rising u14 values, the native still curve shape."""
    return [index * 585 + shift for index in range(28)]


def still_curves() -> dict:
    """The three channel curves of a still-n or hardware V2 recipe."""
    return {channel: {"widths": WIDTHS, "points": curve_points(index)}
            for index, channel in enumerate(("red", "green", "blue"))}


def live_fit() -> dict:
    """The optional REC live fit: one Q10 matrix and three u14 curves."""
    return {"matrix": MATRIX, "red": curve_points(0),
            "green": curve_points(1), "blue": curve_points(2)}


def document(name, *, short=None, description=None, input=None, base="provia",
             mode=None, curves=None, live=None) -> bytes:
    """A film document plus the optional catalog fields the LUT UI keeps and
    the prepared mode's still and live payloads."""
    fields = {"name": name, "base": base}
    if short is not None:
        fields["short"] = short
    if description is not None:
        fields["description"] = description
    if input is not None:
        fields["input"] = input
    if mode is not None:
        fields["mode"] = mode
    if curves is not None:
        fields["matrix"] = MATRIX
        fields["tone_curve"] = curves
    if live is not None:
        fields["live"] = live
    return (json.dumps(fields, indent=2) + "\n").encode("ascii")


def companion(document_bytes, table=None) -> bytes:
    """The FML1 companion: magic, document CRC, node CRC, node count, nodes."""
    table = nodes() if table is None else table
    header = struct.pack(
        "<4sIII", b"FML1", zlib.crc32(document_bytes), zlib.crc32(table), NODES
    )
    return header + table


def prepared(path, name, *, short=None, description=None, input=None,
             mode=None, curves=None, live=None) -> dict:
    """One prepared DR100 pair: <path>.JSN and <path>.LUT."""
    text = document(name, short=short, description=description, input=input,
                    mode=mode, curves=curves, live=live)
    return {f"{ROOT}/{path}.JSN": text, f"{ROOT}/{path}.LUT": companion(text)}


def prepared_dr400(path, name, *, short=None, description=None, input=None,
                   mode=None, curves=None, live=None) -> dict:
    text = document(name, short=short, description=description, input=input,
                    mode=mode, curves=curves, live=live)
    return {f"{ROOT}/{path}.JS4": text, f"{ROOT}/{path}.LU4": companion(text)}


def cube(title=None, *, size=33, one_d=False, input=None, domain=True) -> bytes:
    """A .cube header, enough for the catalog's first-2 KiB read."""
    lines = []
    if input is not None:
        lines.append(f"# INPUT {input}")
    if title is not None:
        escaped = title.replace('"', "'")
        lines.append(f'TITLE "{escaped}"')
    if one_d:
        lines.append("LUT_1D_SIZE 4096")
    if size is not None:
        lines.append(f"LUT_3D_SIZE {size}")
    if domain:
        lines.append("DOMAIN_MIN 0 0 0")
        lines.append("DOMAIN_MAX 1 1 1")
    lines.append("0.0 0.0 0.0")
    return ("\n".join(lines) + "\n").encode("ascii")


def files() -> dict[str, bytes]:
    """The fixture tree: a root set plus three group folders."""
    tree = {}
    # Root: prepared pairs, a DR400-only pair, a lone companion, .cube entries.
    tree.update(prepared("NEUTRAL", "Studio Neutral", description="Neutral color for controlled light."))
    tree.update(prepared("COAST", "Coastal Haze", short="COAST"))
    tree.update(prepared_dr400("COAST", "Coastal Haze", short="COAST"))
    tree.update(prepared("LONG", "Late Summer Warm Look 12"))
    tree["FUJIMOD/LUTS/LONE.LUT"] = companion(document("Unused", base="provia"))
    tree[f"{ROOT}/K2383.CUB"] = cube("Kodak 2383", input="F-LOG")
    tree[f"{ROOT}/ROLL1D.CUB"] = cube("Studio Roll-off", size=None, one_d=True)
    tree[f"{ROOT}/BIG129.CUB"] = cube("Oversized Print", size=129)
    tree[f"{ROOT}/JUNK.CUB"] = b"not a cube\n"
    tree[f"{ROOT}/SCAN.CUB"] = cube("Unlabeled Scan")
    tree[f"{ROOT}/LOGC3.CUB"] = cube("C3 Print Test", input="LOG C3")
    # PRINT
    tree.update(prepared("PRINT/K2383", "Kodak 2383", description="Warm print highlights."))
    tree.update(prepared("PRINT/K2393", "Kodak 2393", description="Dense shadows."))
    tree.update(prepared_dr400("PRINT/K2393", "Kodak 2393", description="Dense shadows."))
    tree.update(prepared("PRINT/F3510", "Fuji 3510", short="3510"))
    # CREATIVE: one explicit short, one TITLE-only input, one title-only name.
    tree.update(prepared("CREATIVE/AMBER", "Amber Evening", short="AMBR", input="F-LOG",
                         description="Warm light with soft upper tones."))
    tree.update(prepared("CREATIVE/BLUEHR", "Blue Hour", input="LOG C3"))
    tree.update(prepared("CREATIVE/CEDAR", "Cedar & Stone", description="Muted greens."))
    tree[f"{ROOT}/CREATIVE/FADE.CUB"] = cube("Rec.709 Fade")
    tree[f"{ROOT}/CREATIVE/SUNSET.CUB"] = cube("Sunset", size=65, input="F-LOG")
    # MYLUTS: eight more prepared pairs.
    for number in range(1, 9):
        tree.update(prepared(f"MYLUTS/MYLUT{number:02d}", f"My LUT {100 + number}",
                             description=f"Synthetic table {number:02d}."))
    # The newer still modes. A hardware document carries its whole recipe and
    # needs no companion; the .LUT beside ZEBRA is not a valid companion, so a
    # catalog that tried to bind it would break the entry. still-n binds both
    # DR bases. VIOLET is a still-n document without its pair and XENON names a
    # mode the engine does not know (its companion still binds).
    tree[f"{ROOT}/ZEBRA.JSN"] = document(
        "Zebra Hardware", input="F-LOG", mode="hardware",
        curves=still_curves(), live=live_fit())
    tree[f"{ROOT}/ZEBRA.LUT"] = b"not a companion\n"
    tree.update(prepared("WARMSTL", "Warm Neon Still", mode="still-n",
                         curves=still_curves(), live=live_fit()))
    tree.update(prepared_dr400("WARMSTL", "Warm Neon Still", mode="still-n",
                               curves=still_curves(), live=live_fit()))
    tree[f"{ROOT}/VIOLET.JSN"] = document("Violet Draft", mode="still-n",
                                          curves=still_curves(), live=live_fit())
    tree.update(prepared("XENON", "Xenon Unknown Mode", mode="matrix"))
    return tree


def short_from_name(name: str) -> str:
    """The catalog rule: first run of >= 3 digits, else the first word."""
    for match in re.finditer(r"\d+", name):
        if len(match.group()) >= 3:
            return match.group()[:6]
    for match in re.finditer(r"[A-Za-z0-9]+", name):
        return match.group().upper()[:6]
    return "LUT"


# (group, stem, name, JSN short, input, status, prepared, bases, edge, description)
ENTRIES = (
    ("", "NEUTRAL", "Studio Neutral", None, "UNKNOWN", "READY", 1, 1, 0,
     "Neutral color for controlled light."),
    ("", "COAST", "Coastal Haze", "COAST", "UNKNOWN", "READY", 1, 3, 0, ""),
    ("", "LONG", "Late Summer Warm Look 12", None, "UNKNOWN", "READY", 1, 1, 0, ""),
    ("", "LONE", "LONE", None, "UNKNOWN", "BROKEN_UNREADABLE", 0, 0, 0, ""),
    ("", "K2383", "Kodak 2383", None, "F-LOG", "NOT_PREPARED", 0, 0, 33, ""),
    ("", "ROLL1D", "Studio Roll-off", None, "UNKNOWN", "BROKEN_1D", 0, 0, 0, ""),
    ("", "BIG129", "Oversized Print", None, "UNKNOWN", "BROKEN_SIZE", 0, 0, 129, ""),
    ("", "JUNK", "JUNK", None, "UNKNOWN", "BROKEN_UNREADABLE", 0, 0, 0, ""),
    ("", "SCAN", "Unlabeled Scan", None, "UNKNOWN", "INPUT_NEEDED", 0, 0, 33, ""),
    ("", "LOGC3", "C3 Print Test", None, "LOG C3", "NOT_PREPARED", 0, 0, 33, ""),
    ("CREATIVE", "AMBER", "Amber Evening", "AMBR", "F-LOG", "READY", 1, 1, 0,
     "Warm light with soft upper tones."),
    ("CREATIVE", "BLUEHR", "Blue Hour", None, "LOG C3", "READY", 1, 1, 0, ""),
    ("CREATIVE", "CEDAR", "Cedar & Stone", None, "UNKNOWN", "READY", 1, 1, 0, "Muted greens."),
    ("CREATIVE", "FADE", "Rec.709 Fade", None, "REC.709", "NOT_PREPARED", 0, 0, 33, ""),
    ("CREATIVE", "SUNSET", "Sunset", None, "F-LOG", "NOT_PREPARED", 0, 0, 65, ""),
    ("MYLUTS", "MYLUT01", "My LUT 101", None, "UNKNOWN", "READY", 1, 1, 0, "Synthetic table 01."),
    ("MYLUTS", "MYLUT02", "My LUT 102", None, "UNKNOWN", "READY", 1, 1, 0, "Synthetic table 02."),
    ("MYLUTS", "MYLUT03", "My LUT 103", None, "UNKNOWN", "READY", 1, 1, 0, "Synthetic table 03."),
    ("MYLUTS", "MYLUT04", "My LUT 104", None, "UNKNOWN", "READY", 1, 1, 0, "Synthetic table 04."),
    ("MYLUTS", "MYLUT05", "My LUT 105", None, "UNKNOWN", "READY", 1, 1, 0, "Synthetic table 05."),
    ("MYLUTS", "MYLUT06", "My LUT 106", None, "UNKNOWN", "READY", 1, 1, 0, "Synthetic table 06."),
    ("MYLUTS", "MYLUT07", "My LUT 107", None, "UNKNOWN", "READY", 1, 1, 0, "Synthetic table 07."),
    ("MYLUTS", "MYLUT08", "My LUT 108", None, "UNKNOWN", "READY", 1, 1, 0, "Synthetic table 08."),
    ("PRINT", "F3510", "Fuji 3510", "3510", "UNKNOWN", "READY", 1, 1, 0, ""),
    ("PRINT", "K2383", "Kodak 2383", None, "UNKNOWN", "READY", 1, 1, 0, "Warm print highlights."),
    ("PRINT", "K2393", "Kodak 2393", None, "UNKNOWN", "READY", 1, 3, 0, "Dense shadows."),
    # The still modes: hardware needs no companion (its .LUT is ignored),
    # still-n binds both bases, a still-n document without its pair and an
    # unknown mode are unreadable.
    ("", "VIOLET", "Violet Draft", None, "UNKNOWN", "BROKEN_UNREADABLE", 0, 0, 0, ""),
    ("", "WARMSTL", "Warm Neon Still", None, "UNKNOWN", "READY", 1, 3, 0, ""),
    ("", "XENON", "XENON", None, "UNKNOWN", "BROKEN_UNREADABLE", 0, 0, 0, ""),
    ("", "ZEBRA", "Zebra Hardware", None, "F-LOG", "READY", 1, 1, 0, ""),
)


def expected(include_groups: bool = True) -> list[dict]:
    """The catalog the reader must publish for `files()`, in catalog order.

    `include_groups=False` keeps only the entries directly in FUJIMOD/LUTS: a
    catalog that cannot list folders (lib/cardio reports FM_CARDIO_UNSUPPORTED
    on such a body) publishes the root's files only."""
    rows = []
    for group, stem, name, short, cube_input, status, is_prepared, bases, edge, description in ENTRIES:
        if group and not include_groups:
            continue
        rows.append({
            "path": f"{group}\\{stem}" if group else stem,
            "group": group,
            "stem": stem,
            "name": name[:39],
            "description": description[:95],
            "short": ("STUDI2" if stem == "ROLL1D" else short or short_from_name(name[:39])),
            "input": cube_input,
            "status": STATUS[status],
            "prepared": is_prepared,
            "bases": bases,
            "edge": edge,
        })
    rows.sort(key=lambda row: (0 if not row["group"] else 1, row["group"].upper(),
                               row["name"].upper(), row["path"].upper()))
    return rows


def write(directory) -> dict[str, bytes]:
    """Write the tree under `directory` (creating FUJIMOD/LUTS)."""
    tree = files()
    directory = Path(directory)
    for path, data in tree.items():
        target = directory / path
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    return tree


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output", type=Path, help="directory to write FUJIMOD/LUTS under")
    parser.add_argument("--json", action="store_true", help="print the expected catalog as JSON")
    arguments = parser.parse_args(argv)
    tree = write(arguments.output)
    print(f"wrote {len(tree)} files to {arguments.output}")
    if arguments.json:
        print(json.dumps(expected(), indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())

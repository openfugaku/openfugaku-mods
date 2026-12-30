"""The site prototype's TILES film artwork, generated from icon_sets.

Fujifilm's stock film icons are never published. The site's film choice
strip instead draws our FILM ICONS TILES pack (review set A): the same
geometry the camera's icon-packs builder compiles, refitted to the Q menu's
80x48 cell. This writes one checked TypeScript module of SVG strings; the
prototype turns each into a CSS mask. A missing id keeps the site's word
fallback.

    python3 decomp/mods/lib/films/film_tiles_svg.py            # write
    python3 decomp/mods/lib/films/film_tiles_svg.py --check    # stale check
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]

from decomp.mods.lib.films import film_icon_packs as icon_packs  # noqa: E402
from decomp.mods.lib.films import icon_sets  # noqa: E402

OUTPUT = ROOT / "fujimod/apps/web/src/design/film-tiles.generated.ts"

# The stock film-choice ids the prototype's custom settings editor uses.
FILM_IDS = {
    0x1DC: "provia",
    0x1DD: "velvia",
    0x1DE: "astia",
    0x1DF: "pro-neg-hi",
    0x1E0: "pro-neg-std",
    0x1E1: "monochrome",
    0x1E2: "mono-ye",
    0x1E3: "mono-r",
    0x1E4: "mono-g",
    0x1E5: "classic-chrome",
    0x1E6: "sepia",
}


def _polygons(geometry):
    if geometry.is_empty:
        return []
    if geometry.geom_type == "Polygon":
        return [geometry]
    found = []
    for part in getattr(geometry, "geoms", []):
        found += _polygons(part)
    return found


def _number(value: float) -> str:
    text = f"{value:.3f}".rstrip("0").rstrip(".")
    return "0" if text in ("", "-0") else text


def _path_data(geometry) -> str:
    data = []
    for polygon in _polygons(geometry):
        for ring in (polygon.exterior, *polygon.interiors):
            points = list(ring.coords)[:-1]
            if len(points) < 3:
                continue
            data.append("M" + " ".join(f"{_number(x)} {_number(y)}" for x, y in points) + "Z")
    return "".join(data)


def svg(slug: str) -> str:
    """One TILES film in the Q menu's 80x48 cell, ink as a filled path."""
    layers = icon_sets.q_layers("a", icon_packs.GEOMETRY_SLUG.get(slug, slug))
    paths = []
    for paint, geometry in layers:
        if paint != "ink":
            raise ValueError(f"TILES {slug}: fixed-color layers are not supported")
        data = _path_data(geometry)
        if data:
            paths.append(f'<path fill-rule="evenodd" d="{data}"/>')
    if not paths:
        raise ValueError(f"TILES {slug}: no ink")
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="80" height="48" '
            'viewBox="0 0 80 48">' + "".join(paths) + "</svg>")


def artwork() -> dict[int, str]:
    return {resource: svg(slug) for resource, slug in FILM_IDS.items()}


def render() -> str:
    lines = [
        "/* Generated from the FILM ICONS TILES pack geometry. Do not edit. */",
        "export const filmTileArtwork: Readonly<Record<number, string>> = {",
    ]
    for resource, source in artwork().items():
        if "`" in source or "${" in source:
            raise ValueError(f"TILES {resource:#x}: SVG cannot be a template literal")
        lines.append(f"  {resource:#x}: `{source}`,")
    lines.append("};")
    return "\n".join(lines) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="fail if the checked file is stale")
    args = parser.parse_args()
    text = render()
    if args.check:
        if not OUTPUT.exists() or OUTPUT.read_text() != text:
            sys.exit(f"stale: {OUTPUT.relative_to(ROOT)}")
        return
    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    OUTPUT.write_text(text)
    print("wrote", OUTPUT.relative_to(ROOT))


if __name__ == "__main__":
    main()

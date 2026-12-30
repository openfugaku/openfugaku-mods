"""What bake_font.py reads and writes, for the build graph."""
import json
from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

LIB = Path(__file__).resolve().parent
ROOT = LIB.parents[4]


def plan(_target, _selection) -> GeneratorPlan:
    fonts = {ROOT / face["font"] for face in json.loads((LIB / "font.json").read_text())["faces"]}
    return GeneratorPlan(
        ("focal_latin_font.c",),
        (LIB / "font.json", ROOT / "decomp/mods/lib/glyphs-baked/bake.py", ROOT / "uv.lock", *sorted(fonts)),
    )

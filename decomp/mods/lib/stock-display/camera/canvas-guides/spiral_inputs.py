"""Declare the inputs and outputs of the golden spiral artwork."""
from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

ROOT = Path(__file__).resolve().parents[6]


def plan(_target, _selection) -> GeneratorPlan:
    inputs = (
        ROOT / "decomp/mods/lib/framing/icons.py",
        ROOT / "decomp/mods/lib/framing/icons/ratio_numerals.svg",
        ROOT / "tools/gvff.py",
        ROOT / "tools/gvff_from_svg.py",
        ROOT / "decomp/mods/lib/resources/plate_icon.py",
        ROOT / "uv.lock",
    )
    names = (*(f"FM_CanvasGuides_spiral_{corner}_{canvas}"
               for corner in ("bottom_left", "bottom_right", "top_left", "top_right")
               for canvas in ("landscape", "portrait")),
             "bitmap_resources.generated")
    return GeneratorPlan(tuple(f"{name}.c" for name in names), inputs)

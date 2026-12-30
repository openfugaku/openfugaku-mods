"""Declare the drawn sources and grouped bitmap outputs of the framing artwork."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan


ROOT = Path(__file__).resolve().parents[4]


def plan(_target, _selection) -> GeneratorPlan:
    # The numerals are drawn in icons/ratio_numerals.svg; no firmware is read.
    inputs = (
        ROOT / "decomp/mods/lib/framing/icons/ratio_numerals.svg",
        ROOT / "tools/gvff.py",
        ROOT / "tools/gvff_from_svg.py",
        ROOT / "decomp/mods/lib/resources/plate_icon.py",
        ROOT / "uv.lock",
    )
    ratios = ("3_2", "4_3", "16_9", "37_20", "47_20", "239_100", "65_24",
              "17_6", "3_4", "1_1", "7_6", "5_4")
    names = (
        *(f"shape_{name}_icon" for name in (
            "golden", "aspect", "surround", "dynamic_symmetry", "guideline_none",
            "guideline_grid9", "guideline_grid24", "guideline_hd")),
        *(f"shape_golden_spiral_{corner}_icon"
          for corner in ("bottom_left", "bottom_right", "top_left", "top_right")),
        *(f"shape_aspect_{ratio}_icon" for ratio in ratios),
        *(f"shape_surround_{style}_{use}"
          for style in ("black", "semi_transparent", "line") for use in ("icon", "row")),
        "bitmap_resources.generated",
    )
    return GeneratorPlan(tuple(f"{name}.c" for name in names), inputs)

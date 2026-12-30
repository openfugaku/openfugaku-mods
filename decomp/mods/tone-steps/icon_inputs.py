"""Declare the numeric Q glyph producer's shared stroke renderer."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

ROOT = Path(__file__).resolve().parents[3]


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(
        tuple(f"tone_q_{index}.generated.c" for index in range(10)),
        (ROOT / "decomp/mods/lib/menu-stock-choices/noise/icons.py", ROOT / "tools/gvff.py"),
    )

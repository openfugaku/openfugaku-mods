"""Declare the v3 protected-key and change-dot row value icons."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

ROOT = Path(__file__).resolve().parents[3]


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(
        ("recipes_key_icon.c", "recipes_dot_icon.c"),
        (ROOT / "decomp/mods/recipes/icons/protected_key.svg",
         ROOT / "decomp/mods/recipes/icons/change_dot.svg",
         ROOT / "tools/gvff.py", ROOT / "tools/gvff_from_svg.py", ROOT / "uv.lock"),
    )

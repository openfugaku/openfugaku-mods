"""Declare the shape settings icon's shared plate geometry inputs."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan


ROOT = Path(__file__).resolve().parents[4]


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(
        ("shape_page_icon.c",),
        (ROOT / "decomp/mods/lib/resources/plate_icon.py", ROOT / "tools/gvff.py", ROOT / "uv.lock"),
    )

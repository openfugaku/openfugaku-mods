"""Declare the D Range Priority icon's shared plate geometry inputs."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

ROOT = Path(__file__).resolve().parents[3]


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(
        ("d_range_priority_icon.c",),
        (ROOT / "decomp/mods/lib/resources/plate_icon.py", ROOT / "tools/gvff.py", ROOT / "uv.lock"),
    )

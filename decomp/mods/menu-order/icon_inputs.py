"""Declare the AE/AF lock icon producer's inputs and output."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

ROOT = Path(__file__).resolve().parents[3]


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(
        ("ae_af_lock_icon.c",),
        (ROOT / "decomp/mods/lib/resources/plate_icon.py", ROOT / "tools/gvff.py", ROOT / "uv.lock"),
    )

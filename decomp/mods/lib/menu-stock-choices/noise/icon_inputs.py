"""Declare the original noise reduction icon producer's inputs and outputs."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

ROOT = Path(__file__).resolve().parents[5]


def plan(_target, _selection) -> GeneratorPlan:
    levels = ("luma_off", "color_low", "speckle", "off")
    return GeneratorPlan(
        tuple(f"noise_reduction_q_{level}.generated.c" for level in levels),
        (ROOT / "tools/gvff.py",),
    )

"""Declare the EXR II headroom table generator's inputs."""
from pathlib import Path

from decomp.mods.lib.development.headroom import tables
from decomp.tools.mod_ninja_assets import GeneratorPlan


def plan(_target, _selection) -> GeneratorPlan:
    """The shared curve and parameters; no firmware input."""
    return GeneratorPlan(tables.OUTPUTS, (*tables.INPUTS, Path(__file__).resolve().parents[6] / 'uv.lock'))

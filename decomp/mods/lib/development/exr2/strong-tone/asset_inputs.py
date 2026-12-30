"""Declare cfgdata read while discovering the STRONG table inputs."""

from collections.abc import Mapping
from pathlib import Path

from decomp.tools import ninja_python_inputs
from decomp.tools.mod_ninja_assets import GeneratorPlan
from decomp.mods.lib.films.generate import cfg_body
from tools import firmware_registry as registry

ROOT = Path(__file__).resolve().parents[6]
OUTPUTS = ("d_range_priority_strong.h",)


def plan(target: Mapping[str, object] | None, _selection: tuple[str, ...]) -> GeneratorPlan:
    """Declare the update file with the target's factory cfgdata before the generator discovers it."""
    if target is None or not isinstance(target.get("firmware"), str):
        raise ValueError("The STRONG table asset plan needs a firmware target")

    cfgdata = registry.source_path(registry.load(cfg_body(target["firmware"])))
    # The generator loads lib/films' generator by file path to read the
    # X100VI film records; declare that module and everything it imports.
    films = ninja_python_inputs.script_inputs(
        [ROOT / "decomp/mods/lib/films/generate.py"], directory=ROOT)
    return GeneratorPlan(OUTPUTS, (cfgdata, *(ROOT / name for name in films)))

"""Declare the processing table generated from this mod's field map."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan


def plan(target, selection):
    return GeneratorPlan(
        ("f_log_processing.generated.h",),
        inputs=(Path("processing.json"), Path("body_processing.json")),
    )

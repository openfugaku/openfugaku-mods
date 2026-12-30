"""Declare the lens distance labels and triangle position tables."""

from decomp.tools.mod_ninja_assets import GeneratorPlan


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(("distance_table.c", "triangle_x.c"), ())

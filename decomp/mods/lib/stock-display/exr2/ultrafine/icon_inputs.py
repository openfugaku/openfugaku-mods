"""Declare the SVG inputs and outputs of the ULTRAFINE icon producer."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

ROOT = Path(__file__).resolve().parents[6]
DIRECTORY = Path(__file__).resolve().parent


def plan(_target, _selection) -> GeneratorPlan:
    from importlib.util import module_from_spec, spec_from_file_location
    spec = spec_from_file_location('jpeg_ultra_fine_icons', DIRECTORY / 'icons.py')
    icons = module_from_spec(spec); spec.loader.exec_module(icons)
    inputs = (
        DIRECTORY / 'icons.py',
        *(DIRECTORY / 'icons' / (name + '.svg') for name in icons.SOURCES),
        ROOT / "tools/gvff.py",
        ROOT / "tools/gvff_from_svg.py",
        ROOT / "uv.lock",
    )
    names = ("sidebar", "q", "message", "letter", "quality", "size_s", "size_m", "size_l",
             "raw_q", "raw_sidebar")
    return GeneratorPlan(tuple(f"jpeg_ultra_fine_{name}.generated.c" for name in names), inputs)

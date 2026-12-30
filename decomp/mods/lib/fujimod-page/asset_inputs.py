"""Declare the FujiMod page's generated row icons and their shared bitmap unit."""

from pathlib import Path
from runpy import run_path

from decomp.tools.mod_ninja_assets import GeneratorPlan
from decomp.tools.modicons import library_svg

ROOT = Path(__file__).resolve().parents[4]


def plan(_target, _selection):
    icons = run_path(str(Path(__file__).with_name('icons.py')))['ICONS']
    return GeneratorPlan((*(name + '.c' for name in icons), 'bitmap_resources.generated.c'), (
        *(library_svg(name) for name in icons.values()),
        ROOT / 'decomp/tools/modicons.py',
        ROOT / 'tools/gvff_from_svg.py',
        ROOT / 'tools/gvff.py',
        ROOT / 'uv.lock',
    ))

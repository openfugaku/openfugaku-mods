"""Declare the real source files consumed by FujiMod's RLE asset generator."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools.release import community

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[2]


def plan(target, selection):
    if target is None:
        raise ValueError("FujiMod RLE assets need an explicit target")
    return GeneratorPlan(
        ("fujimod_assets.generated.h", "fujimod_assets.generated.c"),
        inputs=(
            DIRECTORY / "assets/brand.png",
            DIRECTORY / "assets/glyphs.png",
            DIRECTORY / "assets/glyphs.json",
            ROOT / "decomp/tools/modassets.py",
            DIRECTORY / "render_assets.py",
            ROOT / "tools/release/community.py",
        ),
        environment=community.environment(),
    )

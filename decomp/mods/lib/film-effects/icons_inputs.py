"""Declare the Film Effects icons and their shared plate geometry inputs."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan


ROOT = Path(__file__).resolve().parents[4]


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(
        ("film_borders_icon.c", "light_leaks_icon.c", "negative_icon.c", "date_stamp_icon.c",
         "bitmap_resources.generated.c"),
        (ROOT / "decomp/mods/lib/resources/plate_icon.py", ROOT / "tools/gvff.py", ROOT / "tools/gvff_from_svg.py",
         ROOT / "decomp/mods/lib/film-effects/icons/film_borders.svg",
         ROOT / "decomp/mods/lib/film-effects/icons/negative.svg", ROOT / "uv.lock"),
    )

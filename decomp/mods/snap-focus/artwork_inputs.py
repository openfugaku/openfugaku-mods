"""Declare the snap focus Q value artwork's drawn inputs."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent


def plan(_target, _selection) -> GeneratorPlan:
    return GeneratorPlan(
        ("artwork.c",),
        (
            HERE / "icons/value_letters.svg",
            ROOT / "decomp/mods/lib/framing/icons.py",
            ROOT / "decomp/mods/lib/framing/icons/ratio_numerals.svg",
            ROOT / "decomp/mods/lib/resources/plate_icon.py",
            ROOT / "tools/gvff.py",
            ROOT / "tools/gvff_from_svg.py",
            ROOT / "uv.lock",
        ),
    )

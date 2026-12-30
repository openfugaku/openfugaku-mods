"""Declare the RAW VIEW status icon generator's inputs."""

from pathlib import Path

from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools import firmware_registry as registry

ROOT = Path(__file__).resolve().parents[3]
DIRECTORY = Path(__file__).resolve().parent


def plan(target, _selection) -> GeneratorPlan:
    """The indicator SVG and the target's processor; no firmware bytes."""
    return GeneratorPlan(
        ("raw_view_icon.h", "raw_view_icon.c"),
        (
            DIRECTORY / "generate.py",
            DIRECTORY / "icons/raw_view_status.svg",
            ROOT / "decomp/mods/lib/stock-display/status_levels.py",
            ROOT / "tools/firmware_registry.py",
            registry.load(target["firmware"])["_dir"] / "firmware.json",
            ROOT / "tools/gvff.py",
            ROOT / "tools/gvff_from_svg.py",
            ROOT / "uv.lock",
        ),
    )

"""Declare build-info inputs and legacy environment for Ninja."""

from pathlib import Path

from decomp.mods.fujimod.gen_build_info_asset_inputs import _build_environment
from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools import firmware_registry

ROOT = Path(__file__).resolve().parents[4]
FUJIMOD_DIR = ROOT / "decomp/mods/fujimod"


def plan(target, _selection) -> GeneratorPlan:
    if not isinstance(target, dict) or not (target.get("firmware") or target.get("name")):
        raise ValueError("build-info needs the build target")
    firmware = target.get("firmware") or target["name"]
    entry = firmware_registry.load(firmware)
    return GeneratorPlan(
        ("fm_build_info.c",),
        inputs=(
            FUJIMOD_DIR / "gen_build_info.py",
            FUJIMOD_DIR / "gen_build_info_asset_inputs.py",
            FUJIMOD_DIR / "mod_labels.py",
            entry["_dir"] / "firmware.json",
        ),
        environment=(
            *_build_environment(),
            ("FUJIMOD_MODEL", entry["model"]),
            ("FUJIMOD_FIRMWARE_VERSION", entry["version"]),
        ),
        revision_inputs=("FUJIMOD_SHA",),
    )

"""Declare the checked X-Processor 4 inputs of the headroom table generator."""

from collections.abc import Mapping
from pathlib import Path

from decomp.mods.lib.development.headroom import tables
from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools import firmware_registry as registry

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[5]
LIVE_BLOCK_BASE = 0xfff68000


def plan(target: Mapping[str, object] | None, selection: tuple[str, ...]) -> GeneratorPlan:
    """The shared curve and parameters plus the checked live color block and its encoding."""
    if target is None or not isinstance(target.get("firmware"), str):
        raise ValueError("Headroom tables require a registered firmware target")
    selected = registry.load(target["firmware"])
    if selected["source"]["sha256"] != target.get("firmware_sha256"):
        raise ValueError("Asset target identity differs from registered firmware")
    base = int(target.get("defines", {}).get("XPP_LIVE_COLOR_BASE", "0"), 0)
    if selected["generation"]["processor"] != "X-Processor 4" or base != LIVE_BLOCK_BASE:
        raise ValueError("Headroom tables require the checked X-Processor 4 live color block")
    return GeneratorPlan(
        tables.OUTPUTS,
        (*tables.INPUTS,
         DIRECTORY / "generate.py",
         ROOT / "tools/firmware_registry.py",
         selected["_dir"] / "firmware.json",
         ROOT / "decomp/mods/lib/films/live-preview/encode_xp4.py",
         ROOT / "uv.lock"),
    )

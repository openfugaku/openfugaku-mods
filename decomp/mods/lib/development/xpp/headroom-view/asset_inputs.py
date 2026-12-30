"""Declare the checked X-Processor Pro inputs of the headroom table generator."""

from collections.abc import Mapping
from pathlib import Path
import re

from decomp.mods.lib.development.headroom import tables
from decomp.tools.mod_ninja_assets import GeneratorPlan
from tools import firmware_registry as registry

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[5]
COLOR_UNIT_BASE = 0xfff47000


def plan(target: Mapping[str, object] | None, selection: tuple[str, ...]) -> GeneratorPlan:
    """The shared curve and parameters plus the checked color unit base and encoding."""
    if target is None or not isinstance(target.get("firmware"), str):
        raise ValueError("Headroom tables require a registered firmware target")
    selected = registry.load(target["firmware"])
    if selected["source"]["sha256"] != target.get("firmware_sha256"):
        raise ValueError("Asset target identity differs from registered firmware")
    if selected["generation"]["processor"] != "X-Processor Pro" or not isinstance(target.get("header"), str):
        raise ValueError("Headroom tables require the checked XPP color unit")
    header = ROOT / target["header"]
    bases = re.findall(r"^[ \t]*#define[ \t]+XPP_LIVE_COLOR_BASE[ \t]+"
                       r"(0x[0-9a-fA-F]+)[uU]?[ \t]*(?:(?://|/\*).*)?$",
                       header.read_text(), re.MULTILINE)
    if len(bases) != 1 or int(bases[0], 16) != COLOR_UNIT_BASE:
        raise ValueError("Headroom tables require the checked XPP color unit")
    return GeneratorPlan(
        tables.OUTPUTS,
        (*tables.INPUTS,
         DIRECTORY / "generate.py",
         ROOT / "tools/firmware_registry.py",
         selected["_dir"] / "firmware.json",
         header,
         ROOT / "decomp/mods/lib/films/live-preview/encode.py",
         ROOT / "uv.lock"),
    )

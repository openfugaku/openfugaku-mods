"""Declare the EXR II menu facts and identity generator's host outputs and inputs."""

from pathlib import Path

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[1]
ROOT = HERE.parents[4]


def plan(script: Path, firmware: str | None) -> tuple[tuple[str, ...], tuple[Path, ...]]:
    if script != HERE / "generate.py":
        raise ValueError(f"{script}: unsupported stock menu host generator")
    outputs = ("fm_stock_menu_facts.h", "fm_stock_identity.h")
    inputs = (
        HERE / "generate.py",
        MODS / "stock-menu/exr2/occurrences.json",
        MODS / "menu-tree/stock-occurrences.json",
        MODS / "stock-menu/include/fm_stock_menu.h",
        ROOT / "decomp/tools/mod_stock_occurrences.py",
    )
    return outputs, inputs

"""Declare the EXR II menu ABI generator's host outputs and inputs."""

from pathlib import Path

from tools import firmware_registry, stock_facts

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]


def plan(script: Path, firmware: str) -> tuple[tuple[str, ...], tuple[Path, ...]]:
    if script != HERE / "generate.py":
        raise ValueError(f"{script}: unsupported menu ABI host generator")
    entry = firmware_registry.load(firmware)
    codes = HERE / "target-facts" / f"{firmware}.json"
    return ("fm_menu_abi.h",), (
        HERE / "generate.py",
        *((codes,) if codes.is_file() else ()),
        stock_facts.firmware_file(entry, "facts.json"),
        ROOT / "decomp/mods/lib/resources/stock_choice_inputs.py",
    )

"""Declare the recipe setting-id generator's host output and inputs."""

from pathlib import Path

from tools import firmware_registry
from tools import stock_facts

HERE = Path(__file__).resolve().parent


def plan(script: Path, firmware: str) -> tuple[tuple[str, ...], tuple[Path, ...]]:
    if script != HERE / "generate.py":
        raise ValueError(f"{script}: unsupported recipe setting-id host generator")
    return ("recipes_xp4_ids.generated.h",), (
        HERE / "generate.py",
        HERE / "property_ids.json",
        stock_facts.firmware_file(firmware_registry.load(firmware), "facts.json"),
    )

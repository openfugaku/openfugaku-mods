"""Declare the EXR II input provider's generated inputs to the host check graph."""

from pathlib import Path

from tools import firmware_registry
from tools import stock_facts

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]


def plan(script: Path, firmware: str) -> tuple[tuple[str, ...], tuple[Path, ...]]:
    if script.parent != HERE or script.name != "gen_key_states.py":
        raise ValueError(f"{script}: no host generator declaration")
    entry = firmware_registry.load(firmware)
    catalog = ROOT / "fujimod/catalog/firmware" / entry["_dir"].relative_to(ROOT / "firmware")
    return ("input_key_states_target.h",), (
        entry["_dir"] / "firmware.json", stock_facts.firmware_file(entry, "facts.json"),
        catalog / "control-ids.generated.json", ROOT / "tools/bringup/control_mod.py",
        HERE.parents[1] / "resources/stock_choice_inputs.py",
    )

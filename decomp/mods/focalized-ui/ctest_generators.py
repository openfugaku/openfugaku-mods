"""Declare Focalized UI's generated inputs to the host check graph."""

from pathlib import Path

from tools import firmware_registry
from tools import stock_facts

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]


def plan(script: Path, firmware: str) -> tuple[tuple[str, ...], tuple[Path, ...]]:
    if script.parent != HERE:
        raise ValueError(f"{script}: generator must be in {HERE}")
    entry = firmware_registry.load(firmware)
    identity = entry["_dir"] / "firmware.json"
    common = (
        identity, ROOT / "tools/prepared_inputs.py", HERE.parent / "lib/resources/stock_choice_inputs.py",
        ROOT / "decomp/tools/mod_port.py", ROOT / "decomp/tools/mod_symbols.py", ROOT / "decomp/tools/stock_code.py",
    )
    if script.name == "gen_assets.py":
        return ("component_assets.c", "resources.h"), (*common,
            HERE / "assets" / f"{firmware}.json",
            HERE / "assets" / f"resources-{firmware}.json",
            HERE / "assets/implementation.c.in",
            HERE.parent / "lib/focal/components/include/focal_list_page.h",
        )
    if script.name == "gen_stock_screen.py":
        catalog = ROOT / "fujimod/catalog/firmware" / entry["_dir"].relative_to(ROOT / "firmware")
        return ("stock_screen_facts.h",), (*common,
            stock_facts.firmware_file(entry, "facts.json"),
            catalog / "firmware.json",
            catalog / "ui-scene-names.generated.json",
            catalog / "ui-setting-names.generated.json",
            catalog / "ui-event-codes.generated.json",
        )
    if script.name == "gen_target_facts.py":
        return ("target_facts.generated.h",), (*common, HERE / "target-facts" / f"{firmware}.json")
    raise ValueError(f"{script}: no host generator declaration")

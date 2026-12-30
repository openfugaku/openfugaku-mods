"""Declare the settings generator's host outputs and checked inputs."""

from pathlib import Path

from decomp.mods.lib.settings.output_names import output_names

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]


def plan(script: Path, firmware: str | None) -> tuple[tuple[str, ...], tuple[Path, ...]]:
    if script != HERE / "generate.py":
        raise ValueError(f"{script}: unsupported settings host generator")
    inputs = (
        HERE / "generate.py",
        HERE / "output_names.py",
        HERE / "action-identities.json",
        HERE / "action_identities.py",
        *sorted((HERE / "schemas").glob("*.schema.json")),
        *sorted((ROOT / "repos/json-schema-to-c").glob("*.py")),
        *sorted((ROOT / "repos/json-schema-to-c/js2c").rglob("*.py")),
        ROOT / "repos/json-schema-to-c/jsmn/jsmn.h",
        *sorted(HERE.parents[1].glob("*/actions.def")),
        HERE.parent / "resources/stock_choices.py",
        HERE.parent / "bindings/curated_actions.def",
        HERE.parent / "bindings/stock_actions.def",
    )
    return output_names(), inputs

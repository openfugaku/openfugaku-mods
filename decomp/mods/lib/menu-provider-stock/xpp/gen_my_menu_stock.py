"""Generate the XPP occurrence catalog for MY MENU."""
import argparse
import hashlib
import json
from pathlib import Path

CATALOG = Path(__file__).resolve().with_name("rows.json")
TABS = ("image", "focus", "rec", "flash", "movie", "setup")


def generate(rows):
    paths = set()
    for name, row in sorted(rows.items()):
        keys = row["keys"]
        path = (TABS.index(row["tab"]), *keys)
        if path in paths or len(keys) not in (1, 2):
            raise ValueError(f"{name}: duplicate or unsupported stock row path {path}")
        paths.add(path)
        pinnable = 0 if name == "setup.my_menu_setting" else 1
        child = keys[1] if len(keys) == 2 else -1
        yield f'    {{{path[0]}, {keys[0]}, {child}, {pinnable}, "stock:{name}"}},'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    args = parser.parse_args()
    target = json.loads(args.target.read_text())
    record = json.loads(CATALOG.read_text())["firmwares"].get(target["firmware"])
    if record and record["firmware_sha256"] != target["firmware_sha256"]:
        raise ValueError("Stock occurrence catalog firmware identity differs")
    rows = record["rows"] if record else {}
    output = args.out / "my_menu_stock.generated.h"
    output.write_text("/* Generated stock occurrence catalog. */\n" + "\n".join(generate(rows)) + "\n")
    root = Path(__file__).resolve().parents[5]
    args.inputs.write_text(json.dumps({str(CATALOG.relative_to(root)): hashlib.sha256(CATALOG.read_bytes()).hexdigest()}))


if __name__ == "__main__":
    main()

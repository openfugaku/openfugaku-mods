"""Make the existing checked still-input offsets available to the legacy mode reader."""

import argparse
import json
from pathlib import Path


def header(target):
    fields = {"CCD_RAW": "still_ccd_raw_offset", "CONT_MODE": "still_cont_mode_offset"}
    offsets = {name: target[field] for name, field in fields.items() if field in target}
    if offsets and offsets.keys() != fields.keys():
        raise ValueError("Still-effect modes need both checked input offsets")
    lines = ["/* Generated still-input offsets. */"]
    for name, raw in offsets.items():
        offset = int(raw, 0) if isinstance(raw, str) else raw
        if type(offset) is not int or not 0 <= offset < 0x1000 or offset % 4:
            raise ValueError(f"Invalid still-effect input offset for {name}")
        lines.append(f"#define FM_STILL_EFFECT_{name}_OFFSET {offset:#x}u")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--target", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    args = parser.parse_args()
    target = json.loads(args.target.read_text())
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "fm_still_effect_mode_facts.h").write_text(header(target))
    # The asset driver already declares the checked target as an input.
    args.inputs.write_text("{}\n")


if __name__ == "__main__":
    main()

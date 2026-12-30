#!/usr/bin/env python3
"""Write fm_camera_model.c: the model name of the camera the image is built for and its stock
firmware version, from the firmware registry.

    camera_model.py --out DIR --target TARGET.json [--inputs RECEIPT]
"""
import argparse
import json
from pathlib import Path

from tools import firmware_registry


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--target", required=True, type=Path)
    parser.add_argument("--inputs", type=Path)
    args = parser.parse_args()
    target = json.loads(args.target.read_text())
    entry = firmware_registry.load(target.get("firmware") or target["name"])
    if args.inputs:
        firmware_file = Path(entry["_dir"]) / "firmware.json"
        args.inputs.write_text(json.dumps({
            firmware_file.relative_to(firmware_registry.ROOT).as_posix(): firmware_registry.file_sha256(firmware_file),
        }, sort_keys=True, indent=2) + "\n")
    model, version = entry["model"], entry["version"]
    for text in (model, version):
        if not text.isascii() or not text.isprintable():
            raise ValueError(f"camera-model: {text!r} is not printable ASCII")
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out / "fm_camera_model.c").write_text(
        "/* Build-generated camera model name (camera_model.py). */\n"
        f"const char FM_CameraModel_name[] = {json.dumps(model)};\n"
        f"const char FM_CameraModel_firmwareVersion[] = {json.dumps(version)};\n")


if __name__ == "__main__":
    main()

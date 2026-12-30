"""The host C graph's generator action.

It reads a target's registry entry, so its edges declare the firmware
registry's modules. Compile, link and publish edges run `ninja_actions.py`,
which does not."""

from __future__ import annotations

import json
from pathlib import Path
import subprocess
import sys
import tempfile

from tools.ctest.ninja_actions import run, write_depfile, write_member


def generate(args: list[str]) -> None:
    receipt, script, firmware, outputs_json, arguments_json = args
    outputs, arguments = json.loads(outputs_json), json.loads(arguments_json)

    root = Path.cwd()
    receipt = Path(receipt)
    directory = receipt.parent
    directory.mkdir(parents=True, exist_ok=True)
    registry_inputs = []
    if firmware:
        from tools import firmware_registry
        entry = firmware_registry.load(firmware)
        registry_inputs.append(entry["_dir"] / "firmware.json")
    with tempfile.TemporaryDirectory(prefix="generate-", dir=directory) as temporary:
        stage = Path(temporary)
        target_args = []
        if firmware:
            target = stage / "target.json"
            target.write_text(json.dumps({
                "firmware": firmware, "firmware_sha256": entry["source"]["sha256"],
            }))
            target_args = ["--target", str(target)]
        stage_receipt = stage / "inputs.json"
        out = stage / "out"
        out.mkdir()
        subprocess.run([sys.executable, script, *arguments, "--out", str(out), *target_args,
                        "--inputs", str(stage_receipt)], check=True)
        actual = {str(path.relative_to(out)) for path in out.rglob("*") if path.is_file()}
        if actual != set(outputs):
            raise ValueError(f"{script} generated {sorted(actual)}; expected {sorted(outputs)}")
        receipt_data = stage_receipt.read_text()
        inputs = json.loads(receipt_data)
        if not isinstance(inputs, dict):
            raise ValueError(f"{script} did not produce an input-path mapping")
        write_depfile(receipt, [*registry_inputs, *(root / name for name in inputs)])
        for name in outputs:
            write_member(directory / name, (out / name).read_bytes())
        write_member(receipt, receipt_data)


if __name__ == "__main__":
    run(generate, sys.argv[1:])

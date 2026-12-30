#!/usr/bin/env python3
"""Write fm_build_identity.c: the commit the image is built from, a "+" after it when the tree
had changes, for a page that shows it, so that a photo of the page names the files.

    build_identity.py --out DIR [--inputs RECEIPT]
"""
import argparse
import importlib.util
import json
from pathlib import Path

LIB = Path(__file__).resolve().parent

parser = argparse.ArgumentParser()
parser.add_argument("--out", type=Path, required=True)
parser.add_argument("--inputs", type=Path)
args = parser.parse_args()
spec = importlib.util.spec_from_file_location("fm_build_identity_inputs", LIB / "build_identity_inputs.py")
inputs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(inputs)
args.out.mkdir(parents=True, exist_ok=True)
(args.out / "fm_build_identity.c").write_text(
    "/* Build-generated identity (build_identity.py). */\n"
    f"const char FM_BuildIdentity_commit[] = {json.dumps(inputs.identity())};\n")

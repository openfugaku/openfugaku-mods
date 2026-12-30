#!/usr/bin/env python3
"""Bake font.json into focal_latin_font.c, cache pages for lib/glyphs-baked/pages.

    bake_font.py --out DIR [--inputs RECEIPT]
"""
import argparse
from pathlib import Path

from decomp.mods.lib.glyphs_baked import bake

LIB = Path(__file__).resolve().parent

SYMBOL = "focal_latin_font"

parser = argparse.ArgumentParser()
parser.add_argument("--out", type=Path, required=True)
parser.add_argument("--inputs", type=Path)
args = parser.parse_args()
bake.main(["--spec", str(LIB / "font.json"), "--pages", "--out", str(args.out), "--symbol", SYMBOL,
           *(["--inputs", str(args.inputs)] if args.inputs else [])])

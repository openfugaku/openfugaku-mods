#!/usr/bin/env python3
"""The EXR II film pickers' tables and artwork, and the added films' recipes (decomp/mods/lib/films/generate.py)."""
from decomp.mods.lib.films.generate import generate
from decomp.mods.lib.films.stock_inputs import run_generator

if __name__ == '__main__':
    run_generator(generate)

#!/usr/bin/env python3
"""Generate the selected stock actions' native Q/Fn menu declarations."""
from importlib import import_module
from pathlib import Path
import hashlib
import json
import sys

ROOT = Path(__file__).resolve().parents[5]
stock_generate = import_module('decomp.mods.lib.resources.qfn-stock.generate')
from decomp.mods.lib.resources.stock_choice_inputs import run_generator


def record_generator_source(receipt):
    """Record the imported generator module as a checked asset input."""
    source = Path(stock_generate.__file__).resolve()
    inputs = json.loads(Path(receipt).read_text())
    inputs[source.relative_to(ROOT).as_posix()] = hashlib.sha256(source.read_bytes()).hexdigest()
    Path(receipt).write_text(json.dumps(inputs, sort_keys=True, indent=2) + "\n")


if __name__ == '__main__':
    run_generator(stock_generate.generate_menu,selection=True)
    record_generator_source(sys.argv[sys.argv.index('--inputs') + 1])

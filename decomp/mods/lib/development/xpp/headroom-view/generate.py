"""The headroom view's words for the X-Processor Pro color unit."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
from runpy import run_path

from decomp.mods.lib.development.headroom import tables

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[5]
_spec = importlib.util.spec_from_file_location('xpp_live_color_encode', DIRECTORY.parents[2] / 'films/live-preview/encode.py')
codec = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(codec)
WIDTH_CODES = [2, 2, 3, 4, 5, 5, 5, 6, 6]


def words():
    """{color unit offset: (value, mask)}"""
    return codec.color_words(tables.words(WIDTH_CODES))


def generate(out, target, inputs_path):
    encoded = words()
    tables.write_tables(out, {o: v for o, (v, _) in encoded.items()}, masks={o: m for o, (_, m) in encoded.items()},
                        base='FILM_LIVE_COLOR_BASE', include='xpp_live_color.h', width_codes=WIDTH_CODES)
    declared = run_path(str(DIRECTORY / 'asset_inputs.py'))['plan'](target, ())
    inputs_path.write_text(json.dumps(
        {Path(path).resolve().relative_to(ROOT).as_posix(): hashlib.sha256(Path(path).read_bytes()).hexdigest()
         for path in declared.inputs}, sort_keys=True, indent=2) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    args = parser.parse_args()
    generate(args.out, json.loads(args.target.read_text()), args.inputs)

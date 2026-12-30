"""The headroom view's words for the X-Processor 4 live color block."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
from runpy import run_path

from decomp.mods.lib.development.headroom import curve, tables

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[5]
_spec = importlib.util.spec_from_file_location(
    'xp4_live_color_encode', DIRECTORY.parents[2] / 'films/live-preview/encode_xp4.py')
codec = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(codec)
WIDTH_CODES = [3, 3, 4, 5, 6, 6, 6, 7, 6, 6]       # stock's own standard segments


def words():
    """{block offset: (value, mask)}: white balance, tone gain, matrix, chroma and bands at unity, the log curve, and
    off the stages that stock itself has off for PROVIA. Stage 53c is on there with unity gains; it stays stock's."""
    p = tables.parameters()
    unity = p['nominal_wb_unity']
    if not 0 < unity <= 256:
        raise ValueError('Invalid provisional headroom white balance')
    points = curve.log_curve([16 << code for code in WIDTH_CODES], white=p['white_u14'] / 2,
                             strength=p['log_strength'], input_extent=codec.CURVE_EXTENT)
    return codec.color_words(
        white_balance=(unity,)*3, tone_gain=(codec.UNITY_GAIN,)*40,
        matrix=((1024, 0, 0), (0, 1024, 0), (0, 0, 1024)), width_codes=WIDTH_CODES, points=points,
        chroma=(1024, 0, 1024, 0), band_bounds=(64, 128, 192, 240), bands=((0, 256),)*5,
        bypass=('block21', 'stage_530', 'lut', 'six_axis'))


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

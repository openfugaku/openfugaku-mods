"""Generate RAW VIEW's status icon from its SVG, in the form the target's lib/stock-display draws."""
import argparse
import hashlib
import json
from pathlib import Path
from runpy import run_path

from tools import firmware_registry as registry

DIRECTORY = Path(__file__).resolve().parent
ROOT = DIRECTORY.parents[2]
ICON = DIRECTORY/'icons/raw_view_status.svg'


def icon_gvff():
    """The hand-drawn indicator (icons/raw_view_status.svg) with the stock lettering outline."""
    from dataclasses import replace
    from tools.gvff_from_svg import compile_svg, _word
    vector = compile_svg(ICON)
    paths = []
    for path in vector.paths:
        words = path.words.copy()
        words[0], words[7], words[8], words[9] = 3, 0x1801, 0x1701, _word(.75)
        paths.append(replace(path, words=words))
    return replace(vector, paths=paths).serialize()


def generate_icon(out):
    """The indicator artwork and its resource declaration."""
    out.mkdir(parents=True, exist_ok=True)
    icon = icon_gvff()
    (out/'raw_view_icon.h').write_text(
        '#ifndef RAW_VIEW_ICON_H\n#define RAW_VIEW_ICON_H\n#include "x70_bitmaps.h"\n'
        'extern const struct x70_bitmap_resource raw_view_status_icon;\n'
        '#define RAW_VIEW_STATUS_ICON X70_RESOURCE_ID(raw_view_status_icon)\n#endif\n')
    (out/'raw_view_icon.c').write_text(
        '#include "raw_view_icon.h"\n'
        'static const unsigned char raw_view_icon_gvff[] __attribute__((aligned(8))) = {'+
        ','.join(str(v) for v in icon)+'};\n'
        'X70_BITMAP_RESOURCE(raw_view_status_icon) = { X70_BITMAP_RESOURCE_MAGIC, '
        '36, 36, raw_view_icon_gvff, sizeof raw_view_icon_gvff };\n')


def generate_levels(out):
    """The indicator as the X-Processor 4 display draws it."""
    packed_levels = run_path(str(ROOT/'decomp/mods/lib/stock-display/status_levels.py'))['packed_levels']
    out.mkdir(parents=True, exist_ok=True)
    packed = packed_levels(ICON)
    (out/'raw_view_icon.h').write_text(
        '#ifndef RAW_VIEW_ICON_H\n#define RAW_VIEW_ICON_H\n#include <stdint.h>\n'
        f'extern const unsigned char raw_view_status_levels[{len(packed)}];\n'
        '#define RAW_VIEW_STATUS_ICON ((uint32_t)raw_view_status_levels)\n#endif\n')
    (out/'raw_view_icon.c').write_text(
        '#include "raw_view_icon.h"\n'
        f'const unsigned char raw_view_status_levels[{len(packed)}] = {{'+','.join(str(v) for v in packed)+'};\n')


def generate(out, target, inputs_path):
    if registry.load(target['firmware'])['generation']['processor'] == 'X-Processor 4':
        generate_levels(out)
    else:
        generate_icon(out)
    declared = run_path(str(DIRECTORY/'asset_inputs.py'))['plan'](target, ())
    inputs_path.write_text(json.dumps(
        {Path(path).resolve().relative_to(ROOT).as_posix(): hashlib.sha256(Path(path).read_bytes()).hexdigest()
         for path in declared.inputs}, sort_keys=True, indent=2)+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    args = parser.parse_args()
    generate(args.out, json.loads(args.target.read_text()), args.inputs)

"""The X-T3 5.11 film artwork as mod icons (lib/xpp-icons declarations), written at build time.

Each added film gets three icons, in the X-T3's stock format (12-byte icon records, kind 1:
GVFF vector data, the stock film icons' own sizes):
- picker (36x36): the I.Q. picker strip and the Fn list draw it from record word 4;
- q (80x48): the Q tile;
- badge (150x42): the I.Q. menu row value and the I.Q. picker list column (record word 1).
Classic Neg., Bleach Bypass, Nostalgic Neg. and REALA ACE take the X100VI 1.31's own icons
byte for byte (lib/films/ui_assets.py ICONS and BADGES): the X100VI draws the same art family
as the X-T3 (its STD, V, S, Cc, NH, NS, E and SEPIA badges and ten stock Q icons equal the
X-T3's). Neutral has no stock artwork: lib/films' film_icons.py cuts it from the X-T3's own
MONOCHROME canister in each size (picker 0xff000868, Q 0xff0007b7, badge 0xff000867), read
through the X-T3 icon getters' split table (target symbols icon_table, icon_last_table).

The Q data (FILM_XT3_ICONS_DATA_SECTION) is X70_CODE_RODATA in the mod region; the picker and
badge data are ordinary read-only data, which the X-T3 links into its data region. Their records are
ordinary XPP_ICON records, so every icon gets a link-time ID. The output is build output
only: the extracted and derived bytes are never committed.

    python generate.py --out DIR --target TARGET.json --inputs RECEIPT.json   (modassets)
"""
import importlib.util
import json
import struct
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]

FIRMWARE = 'xt3-511'
# film_xt3_icons.h FILM_XT3_ICONS, as lib/films' slugs.
X100VI_SLUGS = ['classic-neg', 'bleach-bypass', 'nostalgic-neg', 'reala-ace']
DRAWN_SLUGS = ['neutral']
SLUGS = X100VI_SLUGS + DRAWN_SLUGS
SIZES = {'picker': (36, 36), 'q': (80, 48), 'badge': (150, 42)}
# film_xt3_icons.h FILM_XT3_ICONS_DATA_SECTION: the styles whose data stays in the mod region.
DATA_STYLES = ('q',)
DATA_SECTION = '.x70mod.code_rodata.film_xt3_icons'
# The X-T3's MONOCHROME artwork, one per style of SIZES: I.Q. picker MONOCHROME record
# 0x137c5e8 word 4 (picker) and word 1 (badge), Q list key 8 word 4 (Q). The template of the
# drawn designs, as the X70's MONOCHROME is on the X70.
MONOCHROME = (0xff000868, 0xff0007b7, 0xff000867)
# The getters' split table: ids up to LAST_FIRST - 1 from icon_table, LAST_FIRST to
# STOCK_BOUND from icon_last_table (lib/xpp-icons xt3-511/icons.S).
LAST_FIRST, STOCK_BOUND = 0xcdc, 0xce6


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def relative(path):
    return str(Path(path).resolve().relative_to(ROOT))


def c_array(name, blob, section=None):
    placed = f' __attribute__((section(FILM_XT3_ICONS_DATA_SECTION)))' if section else ''
    lines = [f'static const unsigned char {name}[] __attribute__((aligned(8))){placed} = {{']
    lines += ['    ' + ', '.join(f'0x{b:02x}' for b in blob[i:i + 16]) + ',' for i in range(0, len(blob), 16)]
    return lines + ['};']


def x100vi_icons(films):
    """{(slug, style): (width, height, GVFF bytes)}: the X100VI 1.31's own artwork of X100VI_SLUGS."""
    from decomp.mods.lib.films import ui_assets
    _, _, cache = films.x100vi_streams()
    vector = ui_assets.vectors((cache / 'stream-02b602bc.bin').read_bytes())
    ids = dict(ui_assets.ICONS, badge=ui_assets.BADGES)
    icons = {}
    for profile, slug in enumerate(films.X100VI_ORDER):
        if slug in X100VI_SLUGS:
            for style in SIZES:
                icons[slug, style] = (*SIZES[style], vector(ids[style][profile], style)[0])
    return icons


def generate(out, firmware_id):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    if firmware_id == 'xpro3-200':
        # The X-Pro3 2.00's nine added films (lib/films/picker/xpro3-200-xp4) have their own designs and stock ids.
        return load('film_xpro3_icons', HERE / 'xpro3-200-xp4/generate.py').generate(out, firmware_id)
    if firmware_id != FIRMWARE:
        raise StockInputError(f'{firmware_id}: lib/films/xt3-icons draws the X-T3 5.11 artwork only')
    target = json.loads((ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text())
    symbols = {k: int(v, 16) for k, v in target['symbols'].items()}
    films = load('film_sims_xpp_generate', ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py')
    from decomp.mods.lib.films import film_icons
    from tools.film_sim_recipes import Firmware as RegionFirmware
    from tools.gvff import GVFF, catalog_from_layout

    icons = x100vi_icons(films)
    xt3 = films.Firmware(firmware_id, 0xa0000)
    body = RegionFirmware.from_regions([(0, xt3.ram)], tables={})
    entries = catalog_from_layout(body, dict(table=symbols['icon_table'], final_table=symbols['icon_last_table'],
                                             final_first_index=LAST_FIRST, last_index=STOCK_BOUND, kind_bytes=1))
    for key, (width, height) in zip(MONOCHROME, SIZES.values()):
        entry = entries[key]
        if (entry.width, entry.height, entry.kind) != (width, height, 1):
            raise StockInputError(f'{key:#x} is not the {width}x{height} MONOCHROME GVFF')
    icons.update(film_icons.generate(body, entries=entries, templates={film_icons.MONOCHROME: MONOCHROME},
                                     slugs=set(DRAWN_SLUGS), styles=tuple(SIZES)))

    lines = ['/* Generated by lib/films/xt3-icons/generate.py at build time. Do not edit or commit. */',
             '#include "film_xt3_icons.h"', '']
    for slug in SLUGS:
        for style, size in SIZES.items():
            width, height, blob = icons[slug, style]
            if (width, height) != size:
                raise ValueError(f'{slug} {style}: {width}x{height}, not {size}')
            if tuple(int(v) for v in GVFF.parse(blob).size) != size:
                raise ValueError(f'{slug} {style}: GVFF bounds are not {size}')
            name = f"film_xt3_{slug.replace('-', '_')}_{style}"
            lines += c_array(name + '_gvff', blob, style in DATA_STYLES)
            lines.append(f'XPP_ICON({name}_icon, {width}, {height}, {name}_gvff);')
            lines.append('')
    out.mkdir(parents=True, exist_ok=True)
    (out / 'film_xt3_icons.generated.c').write_text('\n'.join(lines))
    sources = [Path(__file__), HERE.parent / 'film_icons.py', HERE.parent / 'ui_assets.py', ROOT / 'tools/gvff.py',
               ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py', ROOT / 'decomp/mods/targets' / f'{firmware_id}.json']
    from tools import firmware_registry as registry
    sources += [registry.source_path(registry.load(firmware_id)), registry.source_path(registry.load('x100vi-131'))]
    return {relative(path): sha256(Path(path).read_bytes()).hexdigest() for path in sources}


if __name__ == '__main__':
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate)

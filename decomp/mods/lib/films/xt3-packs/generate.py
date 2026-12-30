"""X-T3 5.11 FILM ICONS pack data (lib/films/xt3-packs), written at build time.

The TILES and FRAMES packs (lib/films/icon_sets.py geometry, film_icon_packs.py) have one GVFF blob
per film and style: picker 36x36, Q 80x48 and badge 150x42, the sizes of the X-T3's stock film
icons. Each blob is icon_packs.build_blob() on the X-T3's own MONOCHROME icons of that style
(picker 0xff000868, Q 0xff0007b7, badge 0xff000867), whose container (header, three paints,
background rectangle) and ink record it copies. Those bytes are read from the registered
update when the mod is built; the output is build output only and is never committed.

Everything is const data in FILM_XT3_PACKS_DATA_SECTION (the data region): the blobs, the
pointer table film_xt3_pack_blobs[pack][film][style] and the stock id table. Nothing is
built at run time and nothing moves.

    python generate.py --out DIR --target TARGET.json --inputs RECEIPT.json   (modassets)
"""
import importlib.util
import json
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]

FIRMWARE = 'xt3-511'
STYLES = ('picker', 'q', 'badge')
# Films in film_xt3_packs.h order, as icon_packs.SLUGS names them: the 16 stock films, then the
# added films in lib/films/xt3-icons order (FILM_XT3_ICONS).
STOCK_FILMS = ('provia', 'velvia', 'astia', 'classic-chrome', 'pro-neg-hi', 'pro-neg-std', 'eterna', 'sepia',
               'monochrome', 'mono-ye', 'mono-r', 'mono-g', 'acros', 'acros-ye', 'acros-r', 'acros-g')
ADDED_FILMS = ('classic-neg', 'bleach-bypass', 'nostalgic-neg', 'reala-ace', 'neutral')
FILMS = STOCK_FILMS + ADDED_FILMS
# Stock resource ids (index | 0xff000000) per style. I.Q. picker records 0x137c3b0 (word 4 picker,
# word 1 badge; the 8 rows of keys 0 3 1 e d c f 5), the MONOCHROME child 0x137c810 and the ACROS
# child 0x137c238 (each std, Ye, R, G at a stride of 3 ids), and the Q list 0x136ded8 (word 4,
# 16 rows in this film order with ACROS before MONOCHROME and SEPIA last).
STOCK_IDS = {
    'picker': [0x737 + n for n in range(8)] + [0x868, 0x86a, 0x86c, 0x86e] + [0x85c, 0x85f, 0x862, 0x865],
    'q': [0x7ac + n for n in range(7)] + [0x7bb] + [0x7b7 + n for n in range(4)] + [0x7b3 + n for n in range(4)],
    'badge': [0x8f5 + n for n in range(8)] + [0x867, 0x869, 0x86b, 0x86d] + [0x85b, 0x85e, 0x861, 0x864],
}
SIZES = {'picker': (36, 36), 'q': (80, 48), 'badge': (150, 42)}
# The getters' split table: ids up to LAST_FIRST - 1 from icon_table, LAST_FIRST to STOCK_BOUND
# from icon_last_table (lib/xpp-icons xt3-511/icons.S).
LAST_FIRST, STOCK_BOUND = 0xcdc, 0xce6
ALIGN = 8


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def relative(path):
    return str(Path(path).resolve().relative_to(ROOT))


def c_array(name, blob):
    lines = [f'static const unsigned char {name}[] __attribute__((aligned({ALIGN}))) FILM_XT3_PACKS_DATA_SECTION = {{']
    lines += ['    ' + ', '.join(f'0x{b:02x}' for b in blob[i:i + 16]) + ',' for i in range(0, len(blob), 16)]
    return lines + ['};']


def blob_name(pack, film, style):
    return f"film_xt3_{pack}_{film.replace('-', '_')}_{style}"


def stock_catalog(firmware_id):
    """(firmware body, icon catalog) of the X-T3 image, through the getters' split table."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    if firmware_id != FIRMWARE:
        raise StockInputError(f'{firmware_id}: lib/films/xt3-packs draws the X-T3 5.11 icons only')
    from tools.film_sim_recipes import Firmware as RegionFirmware
    from tools.gvff import catalog_from_layout
    target = json.loads((ROOT / 'decomp/mods/targets' / f'{firmware_id}.json').read_text())
    symbols = {k: int(v, 16) for k, v in target['symbols'].items()}
    films = load('film_sims_xpp_generate', ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py')
    xt3 = films.Firmware(firmware_id, 0xa0000)
    body = RegionFirmware.from_regions([(0, xt3.ram)], tables={})
    entries = catalog_from_layout(body, dict(table=symbols['icon_table'], final_table=symbols['icon_last_table'],
                                             final_first_index=LAST_FIRST, last_index=STOCK_BOUND, kind_bytes=1))
    return body, entries


def pack_blobs(body, entries):
    """{(pack name, film, style): GVFF bytes} for every pack, film and style."""
    from decomp.mods.lib.films import film_icon_packs as icon_packs
    templates = icon_packs.check_templates(body, icon_packs.XT3_TEMPLATES, icon_packs.XT3_INK_RECORD, entries)
    for style, key in icon_packs.XT3_TEMPLATES.items():
        entry = entries[key]
        if (entry.width, entry.height) != SIZES[style]:
            raise ValueError(f'{key:#x} is not the {SIZES[style]} MONOCHROME icon')
    for style, ids in STOCK_IDS.items():
        for index in ids:
            entry = entries[0xff000000 | index]
            if (entry.width, entry.height, entry.kind) != (*SIZES[style], 1):
                raise ValueError(f'stock {style} id {index:#x} is not a {SIZES[style]} GVFF')
    blobs = {}
    for name, key, _ in icon_packs.PACKS:
        for film in FILMS:
            paths, q_transform = icon_packs.shape(key, film)
            transform = {'picker': None, 'q': q_transform, 'badge': icon_packs.badge_transform(key, film)}
            for style in STYLES:
                blobs[name, film, style] = icon_packs.build_blob(templates[style], style, paths, transform[style],
                                                                 icon_packs.XT3_INK_RECORD)
    return blobs


def render(blobs):
    from decomp.mods.lib.films import film_icon_packs as icon_packs
    lines = ['/* Generated by lib/films/xt3-packs/generate.py at build time. Do not edit or commit. */',
             '#include "film_xt3_packs.h"', '']
    for (pack, film, style), blob in blobs.items():
        lines += c_array(blob_name(pack, film, style), blob)
    lines += ['', 'const unsigned char *const film_xt3_pack_blobs[FILM_XT3_PACKS][FILM_XT3_PACK_FILMS][FILM_XT3_STYLES]'
              ' FILM_XT3_PACKS_DATA_SECTION = {']
    for pack, _, _ in icon_packs.PACKS:
        lines.append('    {')
        for film in FILMS:
            lines.append('        {' + ', '.join(blob_name(pack, film, style) for style in STYLES) + f'}}, /* {film} */')
        lines.append('    },')
    lines += ['};', '', 'const unsigned int film_xt3_pack_stock_ids[FILM_XT3_PACK_STOCK_FILMS][FILM_XT3_STYLES]'
              ' FILM_XT3_PACKS_DATA_SECTION = {']
    for number, film in enumerate(STOCK_FILMS):
        lines.append('    {' + ', '.join(f'0xff{STOCK_IDS[style][number]:06x}u' for style in STYLES) + f'}}, /* {film} */')
    return '\n'.join(lines + ['};', ''])


def generate(out, firmware_id):
    body, entries = stock_catalog(firmware_id)
    blobs = pack_blobs(body, entries)
    out.mkdir(parents=True, exist_ok=True)
    (out / 'film_xt3_packs.generated.c').write_text(render(blobs))
    sources = [Path(__file__), HERE.parent / 'film_icon_packs.py', HERE.parent / 'icon_sets.py', ROOT / 'tools/gvff.py',
               ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py', ROOT / 'decomp/mods/targets' / f'{firmware_id}.json']
    from tools import firmware_registry as registry
    sources.append(registry.source_path(registry.load(firmware_id)))
    return {relative(path): sha256(Path(path).read_bytes()).hexdigest() for path in sources}


if __name__ == '__main__':
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate)

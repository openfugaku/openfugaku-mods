"""The X-T4 2.12 film artwork as mod icons (lib/xpp-icons declarations), written at build time.

lib/films/xt3-icons' method on the X-T4's own tables: each added film gets a picker (36x36), Q
(80x48) and badge (150x42) icon in the stock format (12-byte records, kind 1 GVFF). Nostalgic
Neg. and REALA ACE take the X100VI 1.31's own icons byte for byte (xt3-icons x100vi_icons);
Neutral is cut by film_icons.py from the X-T4's MONOCHROME canister in each size. Every X-T4
input is a located row of firmware/xt4/2.12/facts.json: the MONOCHROME ids are the I.Q. picker's
MONOCHROME row (recmenu_fsim_mono_table, key 8, words 4 and 1) and the Q list's key 8 (word 4),
the rule that gives the X-T3 generator's own constants on the X-T3; the getters' split is read
from the located icon_width (its renumbered id and its +0x0c bound). Build output only.

The X-S10 3.11 takes the same artwork by the same rule from its own located rows
(firmware/x-s10/3.11/facts.json): its added films are the X-T4's (lib/films/xt4).

    python generate.py --out DIR --target TARGET.json --inputs RECEIPT.json   (modassets)
"""
import importlib.util
import json
import struct
from hashlib import sha256
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]

FIRMWARES = ('xt4-212', 'xs10-311', 'xe4-201', 'xt30ii-204')
XE4_TARGET = ROOT / 'decomp/mods/targets/xe4-201.json'
X100VI_SLUGS = ['nostalgic-neg', 'reala-ace']
DRAWN_SLUGS = ['neutral', 'positive-film']
SLUGS = X100VI_SLUGS + DRAWN_SLUGS
SIZES = {'picker': (36, 36), 'q': (80, 48), 'badge': (150, 42)}
DATA_STYLES = ('q', 'badge')
MONOCHROME_KEY = 0x8                  # MONOCHROME (no filter): the mono child's and the Q list's key
ROW_END, ROWS, RECORDS, RECORD = 0x7FFFFFFE, 0x14, 0x18, 0x30


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def record(fw, table, rows, records, key):
    """The 12 words of the record of `key` in a table (rows/records pointers from its header if None)."""
    if rows is None:
        rows, records = fw.u32(table + ROWS)[0], fw.u32(table + RECORDS)[0]
    for n in range(64):
        row = fw.u32(rows + 8 * n)[0]
        if row == ROW_END:
            break
        if row == key:
            return fw.u32(records + RECORD * n, 12)
    raise KeyError(f'{table:#x}: no row {key:#x}')


def generate(out, firmware_id):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    from tools import firmware_registry as registry
    from tools import stock_facts
    if firmware_id not in FIRMWARES:
        raise StockInputError(f'{firmware_id}: lib/films/xt4-icons draws the X-T4 2.12, X-S10 3.11, X-E4 2.01 and X-T30 II 2.04 artwork only')
    needed = ('icon_width', 'icon_table', 'icon_last_table', 'recmenu_fsim_mono_table',
              'quickmenu_fsim_rows', 'quickmenu_fsim_resources')
    renumbered = None
    donor = firmware_id
    if firmware_id == 'xe4-201':
        # The X-E4's rows are the hand-qualified symbols of its target; its mod-target facts
        # carry no icon rows. The renumbered main-table last id is read from icon_width below.
        symbols = json.loads(XE4_TARGET.read_text())['symbols']
        missing = [name for name in needed if name not in symbols]
        if missing:
            raise StockInputError('not located on xe4-201: ' + ', '.join(missing))
        at = {name: int(symbols[name], 16) for name in needed}
        facts = XE4_TARGET
    else:
        # X-T30 II uses the X-T4's three icons as donor artwork, not as body calibration.
        if firmware_id == 'xt30ii-204':
            donor = 'xt4-212'
        facts = stock_facts.firmware_file(registry.load(donor), 'facts.json')
        rows = json.loads(facts.read_text())['facts']['mod_symbols']['value']['symbols']
        missing = [name for name in needed if name not in rows]
        if missing:
            raise StockInputError(f'not located on {firmware_id}: ' + ', '.join(missing))
        at = {name: rows[name]['address'] for name in needed}
        renumbered, = rows['icon_width']['evidence']['renumbered']
    films = load('film_sims_xpp_generate', ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py')
    xt3 = load('xt3_icons_generate', HERE.parent / 'xt3-icons/generate.py')
    from decomp.mods.lib.films import film_icons
    from tools.film_sim_recipes import Firmware as RegionFirmware
    from tools.gvff import GVFF, catalog_from_layout

    fw = films.Firmware(donor, 0xa0000)
    bound = fw.u32(at['icon_width'] + 0x0c)[0]
    if bound & 0xFFF0F000 != 0xE3002000:
        raise StockInputError(f'icon_width+0xc {bound:08x} is not `movw r2, #bound`')
    stock_bound = ((bound >> 4) & 0xF000) | (bound & 0xFFF)
    if renumbered is not None:
        last_first = (renumbered['target'] & 0xFFFF) + 1
    else:
        # X-E4: icon_width compares the id with movw/movt 0xff000000 + stock_bound - 1 (the main
        # table's last id, 0xff000ec3 at 0x03da63e8) before the second-table branch; require that
        # one pair and no other movw of the same immediate in the getter's head.
        words = fw.u32(at['icon_width'], 12)
        def imm16(word):
            return ((word >> 4) & 0xF000) | (word & 0xFFF)
        pairs = [n for n in range(len(words) - 1)
                 if (words[n] >> 20) & 0xFF == 0x30 and imm16(words[n]) == stock_bound - 1
                 and (words[n + 1] >> 20) & 0xFF == 0x34 and imm16(words[n + 1]) == 0xFF00
                 and (words[n] >> 12) & 0xF == (words[n + 1] >> 12) & 0xF]
        if len(pairs) != 1:
            raise StockInputError(f'icon_width on {firmware_id}: main-table last id pair not unique')
        last_first = stock_bound
    mono = record(fw, at['recmenu_fsim_mono_table'], None, None, MONOCHROME_KEY)
    quick = record(fw, None, at['quickmenu_fsim_rows'], at['quickmenu_fsim_resources'], MONOCHROME_KEY)
    templates = (mono[4], quick[4], mono[1])            # SIZES order: picker, q, badge
    body = RegionFirmware.from_regions([(0, fw.ram)], tables={})
    entries = catalog_from_layout(body, dict(table=at['icon_table'], final_table=at['icon_last_table'],
                                             final_first_index=last_first, last_index=stock_bound, kind_bytes=1))
    for key, (width, height) in zip(templates, SIZES.values()):
        entry = entries[key]
        if (entry.width, entry.height, entry.kind) != (width, height, 1):
            raise StockInputError(f'{key:#x} is not the {width}x{height} MONOCHROME GVFF')
    icons = {key: value for key, value in xt3.x100vi_icons(films).items() if key[0] in X100VI_SLUGS}
    icons.update(film_icons.generate(body, entries=entries, templates={film_icons.MONOCHROME: templates},
                                     slugs=set(DRAWN_SLUGS), styles=tuple(SIZES)))

    lines = ['/* Generated by lib/films/xt4-icons/generate.py at build time. Do not edit or commit. */',
             '#include "film_xt4_icons.h"', '']
    for slug in SLUGS:
        for style, size in SIZES.items():
            width, height, blob = icons[slug, style]
            if (width, height) != size or tuple(int(v) for v in GVFF.parse(blob).size) != size:
                raise ValueError(f'{slug} {style}: not {size}')
            name = f"film_xt4_{slug.replace('-', '_')}_{style}"
            placed = ' __attribute__((section(FILM_XT4_ICONS_DATA_SECTION)))' if style in DATA_STYLES else ''
            lines.append(f'static const unsigned char {name}_gvff[] __attribute__((aligned(8))){placed} = {{')
            lines += ['    ' + ', '.join(f'0x{b:02x}' for b in blob[i:i + 16]) + ',' for i in range(0, len(blob), 16)]
            lines += ['};', f'XPP_ICON({name}_icon, {width}, {height}, {name}_gvff);', '']
    out.mkdir(parents=True, exist_ok=True)
    (out / 'film_xt4_icons.generated.c').write_text('\n'.join(lines))
    sources = [Path(__file__), HERE.parent / 'xt3-icons/generate.py', HERE.parent / 'film_icons.py',
               HERE.parent / 'ui_assets.py', ROOT / 'tools/gvff.py', ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py', facts,
               registry.source_path(registry.load(donor)), registry.source_path(registry.load('x100vi-131'))]
    return {str(Path(p).resolve().relative_to(ROOT)): sha256(Path(p).read_bytes()).hexdigest() for p in sources}


if __name__ == '__main__':
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate)

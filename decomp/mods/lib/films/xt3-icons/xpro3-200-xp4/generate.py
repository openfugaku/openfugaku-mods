"""The X-Pro3 2.00 added-film artwork (the drawn designs of the X-E4 icons with the X-Pro3's own canister)
as mod icons (lib/xpp-icons declarations), written at build time; ../generate.py runs it for the X-Pro3 target.
lib/films/picker/xpro3-200-xp4 README.md.

Each of the 17 added films (film-sims' nine, KO's film sims' eight) gets the list icons, cut by lib/films'
film_icons.py from the X-Pro3's MONOCHROME and MONOCHROME + R canisters in each stock size (kind 1 GVFF):
- picker (36x36): I.Q. picker strip and Fn list, record word 4 (MONOCHROME 0xff0008d2, + R 0xff0008d6: the I.Q.
  MONOCHROME filter list 0x13cd018, keys 8 and 9);
- q (80x48): the Q tile, Q list word 4 (key 8 0xff000824, key 9 0xff000826: records 0x13bc770 rows 12 and 14);
- badge (150x42): the I.Q. row value and the picker list column, word 1 (MONOCHROME 0xff0008d1; the R badge uses it too,
  as on the X-E4).
- info (60x30): the information screen's FILM tile (PROVIA 0xff0006a3; MONOCHROME 0xff0006a8, + R 0xff0006aa, the X-E4's
  0x70a / 0x70f / 0x711 order; emulator, p3filmsui). No 350x68 plate (the X-Pro3 picker has none). The data stays
in the mod region (the X-Pro3 code region has room; its data region is the tighter one). Build output only.

It also writes the LUT film rows' icons C1..C7 (lut_cards.c) as data only, film_lut_c<n>_<style>_gvff in the same four
sizes: C in the letter box, the digit (film_icons.DIGITS) in MONOCHROME + R's notch; the badge cuts the digit into the
canister body (LUT_BADGE_DIGIT).

It also writes the SUB MONITOR film boxes of all 17 (lib/films/picker/xpro3-200-xp4 submon.c): 176x176, 4 bits per pixel
(high nibble first, R<<3 | G<<2 | B<<1), 88 bytes a row, the stock cdot glyph format of PROVIA's box (cdot_glyph_table
record 0x12e), each packed with LZ4 (high compression, no size prefix; lib/lz4) into the table film_xe4_submon_boxes:
15,488 bytes a box unpacked, 0.6 to 1.6 KB packed (16 KB for the 17), which leaves room in the X-Pro3's mod data for KO's eight.
submon/<slug>.png holds each box in the eight panel colours. The drawn boxes get stock's own "WB" label (the white
pixels of PROVIA's box in its top right corner) stamped in white; Kodak Gold and Portra are drawn boxes too, label
included; ETERNA BLEACH BYPASS is stock's ETERNA box (record 0x12a) with its name moved up 4 rows and the PNG's opaque
pixels (subtitle, dark bottom) over it. KO's eight carry a KO mark: KO GOLD and KO PORTRA on the Gold and Portra
boxes, KO ULTRAMAX and KO E100 on UltraMax and E100 boxes, KO C200, KO PRO 400H, KO 100 and
KO SUPERIA X-TRA drawn in the drawn boxes' layout. Stock draws the WB and ISO values in white over PROVIA's box, so
every box keeps those corners dark. No stock bytes are committed.

    python generate.py --out DIR --target TARGET.json --inputs RECEIPT.json   (modassets)
"""
import importlib.util
import json
from hashlib import sha256
from pathlib import Path

import lz4.block

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]

FIRMWARE = 'xpro3-200'
# film-sims' nine, then KO's film sims' eight (decomp/mods/ko-film-sims), in key order: every one has a SUB MONITOR box.
SLUGS = ['nostalgic-neg', 'reala-ace', 'leica-x', 'superia-400', 'portra-400', 'cinestill-800t', 'kodak-gold-200',
         'cinestill-800t-day', 'bleach-bypass',
         'ko-gold', 'ko-ultramax', 'ko-e100', 'ko-portra', 'ko-c200', 'ko-pro-400h', 'ko-100', 'ko-superia-x-tra']
BOXED = SLUGS
SIZES = {'picker': (36, 36), 'q': (80, 48), 'badge': (150, 42), 'info': (60, 30)}
MONOCHROME = (0xff0008d2, 0xff000824, 0xff0008d1, 0xff0006a8)
MONOCHROME_R = (0xff0008d6, 0xff000826, 0xff0008d1, 0xff0006aa)
# The getters' split table (target symbols icon_table / icon_last_table): ids above 0xff000d49 from the last table.
LAST_FIRST, STOCK_BOUND = 0xd4a, 0xd4a
# SUB MONITOR boxes (cdot_glyph_table records {width, height, data}, 12 bytes)
BOX, BOX_STRIDE, PROVIA_BOX, ETERNA_BOX = 176, 88, 0x12e, 0x12a
PANEL = {(255 if n & 8 else 0, 255 if n & 4 else 0, 255 if n & 2 else 0): n for n in range(0, 16, 2)}
WB_LABEL = (140, 0, 176, 20)          # x0, y0, x1, y1 of the stock "WB" label's corner (white pixels of PROVIA's box)
DRAWN = {'nostalgic-neg', 'reala-ace', 'leica-x', 'superia-400', 'cinestill-800t', 'cinestill-800t-day',
         'ko-c200', 'ko-pro-400h', 'ko-100', 'ko-superia-x-tra'}
OVER_STOCK = {'bleach-bypass': ETERNA_BOX}
# LUT film rows (lib/films/picker/xpro3-200-xp4 lut_cards.c, lut-films-xp4): icon C1..C7 for the row of file LUTn, a C in
# MONOCHROME + R's letter box and the digit in its subscript notch, as CINESTILL 800T's C+T. The badge (MONOCHROME's
# 150x42, no notch) cuts the digit into the canister's body right of the C, between the sprocket rows.
LUT_NUMBERS = range(1, 8)
LUT_BADGE_DIGIT = (28.0, 14.5, 40.0, 30.5)   # x0, y0, x1, y1 in the 150x42 badge: the body's solid part


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def relative(path):
    return str(Path(path).resolve().relative_to(ROOT))


def c_array(name, blob, storage='static ', align=8):
    lines = [f'{storage}const unsigned char {name}[] __attribute__((aligned({align}))) = {{']
    lines += ['    ' + ', '.join(f'0x{b:02x}' for b in blob[i:i + 16]) + ',' for i in range(0, len(blob), 16)]
    return lines + ['};']


def stock_box(fw, table, index):
    """Stock's 176x176 cdot glyph `index` as rows of nibbles."""
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    width, height, data = fw.u32(table + 12 * index, 3)
    if (width, height) != (BOX, BOX):
        raise StockInputError(f'cdot glyph {index:#x} is {width}x{height}, not the {BOX}x{BOX} film box')
    raw = fw.ram[data:data + BOX_STRIDE * BOX]
    return [[raw[y * BOX_STRIDE + x // 2] >> (4 if x % 2 == 0 else 0) & 15 for x in range(BOX)] for y in range(BOX)]


def submon_box(slug, fw, table):
    """submon/<slug>.png as the stock glyph bytes (88 bytes a row, high nibble first)."""
    from PIL import Image
    image = Image.open(HERE / 'submon' / f'{slug}.png').convert('RGBA')
    if image.size != (BOX, BOX):
        raise ValueError(f'submon/{slug}.png: {image.size}, not {BOX}x{BOX}')
    if slug in OVER_STOCK:
        base = stock_box(fw, table, OVER_STOCK[slug])
        rows = [row[:] for row in base]
        rows[57:92] = [row[:] for row in base[61:96]]                     # ETERNA's name up 4 rows: room for the subtitle
    else:
        rows = [[None] * BOX for _ in range(BOX)]
    pixels = image.load()
    for y in range(BOX):
        for x in range(BOX):
            r, g, b, a = pixels[x, y]
            if a == 0 and rows[y][x] is not None:
                continue
            if (r, g, b) not in PANEL or a != 255:
                raise ValueError(f'submon/{slug}.png ({x}, {y}): {(r, g, b, a)} is not one of the eight panel colours')
            rows[y][x] = PANEL[r, g, b]
    if slug in DRAWN:
        provia = stock_box(fw, table, PROVIA_BOX)
        x0, y0, x1, y1 = WB_LABEL
        for y in range(y0, y1):
            for x in range(x0, x1):
                if provia[y][x] == 0xe:
                    rows[y][x] = 0xe
    return bytes(rows[y][x] << 4 | rows[y][x + 1] for y in range(BOX) for x in range(0, BOX, 2))


def lut_icons(body, entries):
    """{(n, style): (width, height, GVFF bytes)}: the LUT film rows' C<n> icons in each style of SIZES."""
    import shapely
    from decomp.mods.lib.films import film_icons
    icons = {}
    for index, style in enumerate(SIZES):
        letter_box = film_icons.Template(body, MONOCHROME[index], entries=entries).main
        if style == 'badge':
            stock = film_icons.Template(body, MONOCHROME[index], entries=entries)
            for n in LUT_NUMBERS:
                main = shapely.union_all([film_icons.letter_c(*letter_box), film_icons.DIGITS[n](*LUT_BADGE_DIGIT)])
                icons[n, style] = (stock.width, stock.height, stock.icon(main, None))
            continue
        stock = film_icons.Template(body, MONOCHROME_R[index], entries=entries)
        for n in LUT_NUMBERS:
            icons[n, style] = (stock.width, stock.height,
                               stock.icon(film_icons.letter_c(*letter_box), film_icons.DIGITS[n](*stock.sub)))
    return icons


def generate(out, firmware_id):
    from decomp.mods.lib.resources.stock_choice_inputs import StockInputError
    if firmware_id != FIRMWARE:
        raise StockInputError(f'{firmware_id}: lib/films/xt3-icons/xpro3-200-xp4 draws the X-Pro3 2.00 artwork only')
    target = json.loads((ROOT / 'decomp/mods/targets/xpro3-200-xp4.json').read_text())
    symbols = {k: int(v, 16) for k, v in target['symbols'].items()}
    films = load('film_sims_xpp_generate', ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py')
    from decomp.mods.lib.films import film_icons
    from tools.film_sim_recipes import Firmware as RegionFirmware
    from tools.gvff import GVFF, catalog_from_layout

    fw = films.Firmware(firmware_id, 0xa0000)
    body = RegionFirmware.from_regions([(0, fw.ram)], tables={})
    entries = catalog_from_layout(body, dict(table=symbols['icon_table'], final_table=symbols['icon_last_table'],
                                             final_first_index=LAST_FIRST, last_index=STOCK_BOUND, kind_bytes=1))
    for key, (width, height) in [*zip(MONOCHROME, SIZES.values()), *zip(MONOCHROME_R, SIZES.values())]:
        entry = entries[key]
        if (entry.width, entry.height, entry.kind) != (width, height, 1):
            raise StockInputError(f'{key:#x} is {entry.width}x{entry.height} kind {entry.kind}, not the {width}x{height} '
                                  'MONOCHROME GVFF')
    icons = film_icons.generate(body, entries=entries, templates={film_icons.MONOCHROME: MONOCHROME,
                                                                  film_icons.MONOCHROME_R: MONOCHROME_R},
                                slugs=set(SLUGS), styles=tuple(SIZES))
    lines = ['/* Generated by lib/films/xt3-icons/xpro3-200-xp4/generate.py at build time. Do not edit or commit. */',
             '#include "film_xe4_icons.h"', '',
             '/* XP4_FILMS_NO_ART (LUT-only films): no added film is shown, so none of their artwork is built. The icon',
             ' * records are kept by the link whatever references them, so leaving them out here is what drops them. */',
             '#ifndef XP4_FILMS_NO_ART', '']
    for slug in SLUGS:
        for style, size in SIZES.items():
            width, height, blob = icons[slug, style]
            if (width, height) != size or tuple(int(v) for v in GVFF.parse(blob).size) != size:
                raise ValueError(f'{slug} {style}: not {size}')
            name = f"film_xe4_{slug.replace('-', '_')}_{style}"
            if slug == 'cinestill-800t-day' and style != 'picker':       # NIGHT's art in every size but the picker child list: one data array
                lines.append(f'XPP_ICON({name}_icon, {width}, {height}, film_xe4_cinestill_800t_{style}_gvff);')
                lines.append('')
                continue
            lines += c_array(name + '_gvff', blob)
            lines.append(f'XPP_ICON({name}_icon, {width}, {height}, {name}_gvff);')
            lines.append('')
    lines += ['#endif', '']
    luts = lut_icons(body, entries)              # LUT film rows: data only, lut_cards.c's icon slots point at it
    for n in LUT_NUMBERS:
        for style, size in SIZES.items():
            width, height, blob = luts[n, style]
            if (width, height) != size or tuple(int(v) for v in GVFF.parse(blob).size) != size:
                raise ValueError(f'C{n} {style}: not {size}')
            lines += c_array(f'film_lut_c{n}_{style}_gvff', blob, storage='')
            lines.append('')
    lines += ['#ifndef XP4_FILMS_NO_ART', '']
    names = []
    for slug in BOXED:                       # SUB MONITOR boxes: submon.c unpacks them in place of PROVIA's box
        box = submon_box(slug, fw, symbols['cdot_glyph_table'])
        packed = lz4.block.compress(box, mode='high_compression', compression=12, store_size=False)
        if lz4.block.decompress(packed, uncompressed_size=len(box)) != box:
            raise ValueError(f'{slug}: the packed box does not unpack to itself')
        names.append(f"film_xe4_{slug.replace('-', '_')}_submon")
        lines += c_array(names[-1], packed, align=4)
        lines.append('')
    lines.append('const struct film_xe4_submon_box film_xe4_submon_boxes[FILM_XE4_BOXES] = {')
    lines += [f'    {{{name}, sizeof {name}}},' for name in names]
    lines += ['};', '', '#endif', '']
    out.mkdir(parents=True, exist_ok=True)
    (out / 'film_xpro3_icons.generated.c').write_text('\n'.join(lines))
    sources = [Path(__file__), HERE.parents[1] / 'film_icons.py', ROOT / 'tools/gvff.py',
               ROOT / 'decomp/mods/lib/films/picker/xpp/generate.py', ROOT / 'decomp/mods/targets/xpro3-200-xp4.json',
               *(HERE / 'submon' / f'{slug}.png' for slug in BOXED)]
    from tools import firmware_registry as registry
    sources.append(registry.source_path(registry.load(firmware_id)))
    return {relative(path): sha256(Path(path).read_bytes()).hexdigest() for path in sources}


if __name__ == '__main__':
    from decomp.mods.lib.resources.stock_choice_inputs import run_generator
    run_generator(generate)

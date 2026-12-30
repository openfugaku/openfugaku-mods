"""Generate the film recipes of a body (--body xt20, xt3 or all) and the X-T20's film menu data.

A body is described by a Body (BODIES): its firmware, the segments of its tone curves, the
films it adds, the output files and a reference that reads its stock films. The recipes of
the added films come from the X100VI's film engine, mapped onto the body's stock rows and
refit to the body's tone-curve segments; everything else is the same for every body.

X-T20 2.11 outputs: lib/films/xt20/films.generated.c (the recipes lib/films/xt20's processing
uses), lib/films/xt20-choice/include/film_labels_xt20.generated.c (the film names and descriptions of lib/films'
X-T20 stock-choice rows), and this port's film_menu.generated.c and films.generated.json.
Inputs are the registered firmware only: X-T20 2.11 (stock rows that calibrate the
mapping), X-H1 2.15 (ETERNA, which Fujifilm shipped for this processor) and X100VI 1.31
(the other four film recipes, as in lib/films). Nothing is hand-carried.

X-T3 5.11 outputs: lib/films/xt3/films.generated.c, lib/films/xt3-choice/include/film_labels_xt3.generated.c
and lib/films/xt3/films.generated.json. Inputs: X-T3 5.11 (its stock rows, which calibrate
the mapping, ETERNA among them, and the tone-curve registry that its stock films must
match exactly) and X100VI 1.31. lib/menu-stock-choices/film-xt3/film.generated.c: the stock FILM SIMULATION lists restated
(facts: film-xt3/menu_tables.json). lib/films/picker/xpp/film_sources_xt3.generated.c: the card films' slugs and
recipes, with the added films' curves refit onto the standard segments a card file uses, and per
base the stock slot and the factors that carry a file's matrix and chroma, authored for the X70,
to this body (card_bases). Those read the X70 1.10's films through lib/films/generate.py.

X-T4 2.12 outputs: lib/films/xt4/films.generated.c, lib/films/three-film-choice/include/film_labels_xt4.generated.c,
lib/films/xt4/films.generated.json, film_sources_xt4.generated.c (the SD card films' sources, as the X-T3's; the
X-S10 3.11 loads SD card films with them) and lib/menu-stock-choices/film-xt4/film.generated.c. Inputs: X-T4
2.12 (its stock matrix and chroma rows, which calibrate the mapping, Classic Neg. and Bleach Bypass
among them; its FILM SIMULATION lists through the tables the XP4 sibling locator published in
firmware/xt4/2.12/facts.json) and X100VI 1.31. The X100F's calibration overrides stay off this body.

X-T30 II 2.04 outputs: lib/films/picker/xt30ii-204/films.generated.{c,json} (recipes in the form
lib/film-engine/xp4/class-latches takes) and lib/films/picker/include/xt30ii-204/film_labels_xt30ii.generated.c.
Inputs: X-T30 II 2.04 (its stock rows, which calibrate the mapping) and X100VI 1.31.

    .venv/bin/python decomp/mods/lib/films/picker/xpp/generate.py           # write
    .venv/bin/python decomp/mods/lib/films/picker/xpp/generate.py --check   # compare
    .venv/bin/python decomp/mods/lib/films/picker/xpp/generate.py --body xt3

X-Processor Pro facts used here (xpro-lab docs/research/firmware/film-simulation-path.md):
- The configuration store is the NAND partition image at offset 0xa0000, byte-inverted
  like the rest of the image. Store IDs index it directly; u16 values are little-endian
  and colour coefficients are 13-bit two's complement.
- The X-H1 chain for stored film 18: slot switch -> slot 9 -> selector 6 -> one row per
  table, read through the X-H1's own ID tables (its 0x9bxx IDs are the X-T20's plus 0x10).
- Tone curves are records of a u32 key, nine segment exponents and 28 u16 control points.
  The film curve uses the points with the standard exponents 2,2,3,4,5,5,5,6,6.

X-Processor 4 (X-T3) differences:
- The configuration store sits at the same offset (0xa0000) from the loader's DAT offset
  (0x20274), so 0xc0274 in the inverted DAT.
- A film reaches its matrix through three lookups: stored value -> slot (profile+0x58,
  film_slot_for_stored 0x1d86a14) -> matrix selector (0x1199e9c) -> a store byte read through
  the table at 0x2201dc0 -> the 1-based row of the matrix table 0x2201b90. Chroma reads the
  row from a store byte through 0x2200aec (indexed by slot). The tone curve is a store byte
  through 0x22018e8 (class * 0x12 + selector, then 0x2201618) naming a record of the
  curve registry (lib/films/xt3/curve_registry.py).
- Tone curves are 31 knots, 1 + 3 * 10 cubic Bezier controls, on segments
  3,3,4,5,6,6,6,7,6,6: the X-T20's breakpoints with the last segment split in two.
"""
import argparse
from dataclasses import dataclass
from fractions import Fraction
import hashlib
import json
import re
from pathlib import Path
import tempfile
from typing import Callable
import struct

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[5]
X100F = ROOT / 'decomp/mods/film-sims-x100f'       # the X100F's stored-value port and its tables

from tools import firmware_registry as registry  # noqa: E402
from tools import stock_facts  # noqa: E402

from decomp.mods.lib.films.xt3 import curve_registry  # noqa: E402

MENU_OUT = X100F / 'film_menu.generated.c'
# lib/menu-stock-choices' X-T3 film binding: hand-authored table facts and the generated file.
XT3_TARGET = ROOT / 'decomp/mods/targets/xt3-511.json'
XT3_MENU_DIR = ROOT / 'decomp/mods/lib/menu-stock-choices/film-xt3'
XT3_MENU_FACTS = XT3_MENU_DIR / 'menu_tables.json'
XT3_MENU_OUT = XT3_MENU_DIR / 'film.generated.c'
# lib/menu-stock-choices' X-T4 film binding. No X-T4 mod target exists yet: the tables come from the
# sibling rows of the body's facts, which a generated target's symbols will repeat.
XT4_FACTS = stock_facts.firmware_file(registry.load('xt4-212'), 'facts.json')
XT4_MENU_DIR = ROOT / 'decomp/mods/lib/menu-stock-choices/film-xt4'
XT4_MENU_FACTS = XT4_MENU_DIR / 'menu_tables.json'
XT4_MENU_OUT = XT4_MENU_DIR / 'film.generated.c'
# The X-S10 3.11 takes the X-T4's added films (xs10_shares_xt4_films) and binds its own FILM SIMULATION
# lists, whose property and first row differ (UI_SETP_FILM_SIM 0x446; stock key 0x17 leads each list).
XS10_FACTS = stock_facts.firmware_file(registry.load('xs10-311'), 'facts.json')
XS10_MENU_DIR = XT4_MENU_DIR / 'xs10-311'
XS10_MENU_FACTS = XS10_MENU_DIR / 'menu_tables.json'
XS10_MENU_OUT = XS10_MENU_DIR / 'film.generated.c'
# Its MOVIE SETTING > FILM SIMULATION lists (UI_SETP_FILM_SIM_MOVIE 0x449) for movie-film's xp4 port.
XS10_MOVIE_DIR = ROOT / 'decomp/mods/lib/menu-stock-choices/film-movie/xs10-311'
XS10_MOVIE_FACTS = XS10_MOVIE_DIR / 'menu_tables.json'
XS10_MOVIE_OUT = XS10_MOVIE_DIR / 'film_movie.generated.c'
# The X-E4 2.01 takes the X-T4's added films (xe4_shares_xt4_films) and binds its own FILM
# SIMULATION lists, whose property differs (UI_SETP_FILM_SIM 0x42d). Its table symbols are the
# hand-qualified rows of decomp/mods/targets/xe4-201.json.
XE4_FACTS = stock_facts.firmware_file(registry.load('xe4-201'), 'facts.json')
XE4_MENU_DIR = XT4_MENU_DIR / 'xe4-201'
XE4_MENU_FACTS = XE4_MENU_DIR / 'menu_tables.json'
XE4_MENU_OUT = XE4_MENU_DIR / 'film.generated.c'
TARGET =ROOT / 'decomp/mods/targets/xt20-211.json'
# Offsets of the rows and resources pointers in a stock table header, from the target's menu_layout.
HEADER_OFFSETS = {f['name']: int(f['offset'])
                  for f in json.loads(TARGET.read_text())['menu_layout']['table_header']['fields']}
ROWS_OFFSET, RESOURCES_OFFSET = HEADER_OFFSETS['rows'], HEADER_OFFSETS['resources']
# Targets whose menu_layout generates xpp_menu_header.h (lib/menu/xpp-layout). Other targets'
# tables use the same header layout, so the generator writes the offsets as literals.
MENU_HEADER_TARGETS = ('xt20-211',)
JSON_OUT = ROOT / 'decomp/mods/lib/films/xt20/films.generated.json'
# Hand-derived recipe overrides (film calibration against the X100VI; the X100F port notes "Film calibration").
CALIBRATED = ROOT / 'decomp/mods/lib/films/xt20' / 'calibrated_films.json'
# lib/films' X-T20 object: the slugs card films name and the recipes they start from.
SOURCES_OUT = ROOT / 'decomp/mods/lib/films/picker/xpp/film_sources.generated.c'
# The same sources on the X-T3's film list (ETERNA is a stock film there).
XT3_SOURCES_OUT = ROOT / 'decomp/mods/lib/films/picker/xpp/film_sources_xt3.generated.c'
# The same for the X-T4 family (the X-S10 3.11), where Classic Neg. and Bleach Bypass are stock films too.
XT4_SOURCES_OUT = ROOT / 'decomp/mods/lib/films/picker/xpp/film_sources_xt4.generated.c'
CARD_SLOTS = 10                  # XT20_FILM_CARDS: card-film rows after the seven films
# Every slug a card film may name (lib/films/generate.py's X70 order: stock films, then the
# added films). Stock films have no recipe data on this body: their entries mark every group
# as not given (STOCK_MARK), so what a card film leaves out keeps the stock processing.
STOCK_SLUGS = ['provia', 'velvia', 'astia', 'classic-chrome', 'pro-neg-hi', 'pro-neg-std',
               'monochrome', 'mono-ye', 'mono-r', 'mono-g', 'sepia']
ACROS_SLUGS = ['acros', 'acros-ye', 'acros-r', 'acros-g']      # after the added films, as on the X70
# The stored film value of each stock slug (docs of the setting: MODE_FSIM), whose slot stock processing takes.
STORED = dict(zip(STOCK_SLUGS + ACROS_SLUGS, [0, 3, 1, 13, 12, 11, 7, 9, 8, 10, 5, 14, 16, 15, 17]))
STOCK_MARK = 0x7fff              # outside every schema range (matrix/chroma/shift/points)
ASSETS_DIR = X100F / 'out'          # ignored: extracted X100VI icon bytes (write_assets)
ICON_SIZES = {'picker': (36, 36), 'q': (80, 48)}   # ui_assets.ICONS styles
# Targets whose films without X100VI artwork (Neutral, LEICA X) draw their own icon records,
# declared by lib/films/icon-packs (FILM ICONS), instead of a donor film's stock icon id.
OWN_ICON_TARGETS = ('x100f-212',)
# The I.Q. FILM SIMULATION row value of an added film (word 1 of its recmenu_fsim row): its 150x42 value strip
# icon, as stock's films and the X70 (icons, not names). The X100VI films draw the X100VI's own
# strips (X100VI_VALUE, extracted byte for byte like their picker and Q icons); Neutral, LEICA X and the card films
# draw records of lib/films/icon-packs (film_icon_<slug>_value, STOCK art cut on the camera) and card-films
# (film_card_<k>_value, the strip of the film the card names). FILM ICONS packs answer all of them.
VALUE_ICON_TARGETS = ('x100f-212',)
VALUE_SIZE = (150, 42)
X100VI_VALUE = [0xc14, 0xc12, 0xc15, 0xc13, 0xc0f]   # X100VI 1.31 strips E, N-C, E-B, N-N, R-A (X100VI_ORDER)
X100VI_ORDER = ['eterna', 'classic-neg', 'bleach-bypass', 'nostalgic-neg', 'reala-ace']   # ui_assets profiles
STANDARD = [2, 2, 3, 4, 5, 5, 5, 6, 6]            # the X-T20's tone-curve segments
NEUTRAL_CHROMA = [1024, 1024, 0, 0]
NEUTRAL_TONE = 0                                  # X100VI stored value whose tone Neutral uses (PROVIA)

# Stored values the mod adds, in picker order after the stock colour films.
# Labels as lib/films: the X100VI 1.31 English menu names. ETERNA is Fujifilm's own
# data for this processor.
FILMS = [
    dict(slug='eterna', name='ETERNA', value=18, source='xh1', label='ETERNA'),
    dict(slug='classic-neg', name='Classic Neg.', value=19, source='x100vi', x100vi=19,
         label='CLASSIC Neg.'),
    dict(slug='bleach-bypass', name='Bleach Bypass', value=20, source='x100vi', x100vi=20,
         label='ETERNA BLEACH BYPASS'),
    dict(slug='nostalgic-neg', name='Nostalgic Neg.', value=21, source='x100vi', x100vi=21,
         label='NOSTALGIC Neg.'),
    dict(slug='reala-ace', name='REALA ACE', value=22, source='x100vi', x100vi=22,
         label='REALA ACE'),
    dict(slug='neutral', name='Neutral', value=23, source='identity', label='Neutral'),
    # LEICA X: the X70 card film card-films/builtin/leica-x (213LEICA.JSN): stock Classic Chrome's tone, brightness
    # source and luma bands, with the X70 file's matrix and chroma and the old LEICAX recipe baked in (leica_baked:
    # the film carries the whole look, so a pick writes no camera setting). `base` is the stored value whose stock slot it
    # keeps (Classic Chrome, conversion key 14), `icon_key` the stock row whose artwork it reuses.
    dict(slug='leica-x', name='LEICA X', value=24, source='x70cc', label='LEICA X', base=13, icon_key=14),
]
NEUTRAL_DESCRIPTION = 'PROVIA tone and\nidentity color'
LEICA_DESCRIPTION = 'Leica X look.\nRich warm color, soft\nhighlights, deep blues'
# The X-T20's description box uses its stock font and clips overlong lines.
# Line breaks are presentation only. Recipe names, slugs, and IDs stay stable.
XT20_DESCRIPTIONS = {
    'eterna': 'Soft color and rich\nshadow tone suitable\nfor film look movie',
    'classic-neg': 'Enhanced color with\nhard tonality to\nincrease image depth',
    'bleach-bypass': 'Unique color with low\nsaturation and high contrast\nSuitable for still and movie',
    'reala-ace': 'Faithful color reproduction\nwith hard tonality\nsuitable for various scenes',
    'leica-x': 'Rich warm color, soft\nhighlights, deep blues',
}


def film_label(film, body_slug):
    if body_slug == 'xt20' and film['slug'] == 'leica-x':
        return 'WARM CHROME'
    return film['label']


# The X70 built-in 213LEICA.JSN pass 3 (x70/main before 20261110): Classic Chrome's X70 matrix and a Color-0
# chroma fit, recipe-order chroma (CrCr, CrCb, CbCr, CbCb); this file's recipes hold the store order
# (d0, d1, o0, o1) = [c0, c3, c1, c2]. Pass 4 (the X70 version) bakes the old LEICAX
# recipe into the film so it needs no camera setting; leica_baked() does the same with this body's own numbers:
# - Color +2: the X100F chroma build scales all four chroma terms by cfg(0x1896fd4[slider]) / 128 (COLOR slider =
#   profile +0x55; key 2 (+2) -> slider 6 -> cfg 0x9fcc = 141): Q7 floor of x141/128, the X70's factor too.
# - AUTO WB R+1 B-2: the white-balance gains act on the input before the film matrix (color unit +0x100/+0x104),
#   so the shift is a diagonal scaling of the matrix columns R and B by the gain ratios LEICA_WB_*: this body's
#   emulator, AUTO, color-unit parameters 0x19e803c +0x4c/+0x4e/+0x50 at the still, shift 0 -> R+1 B-2:
#   732/604/2280 -> 754/604/2138 (live view 366/1140 -> 377/1069, the same ratios). The X70 measured 1.029/0.938.
# - Highlight -1: XT20_HIGHLIGHT_LOWER (lib/films/xt20 processing.c, the merge one slider lower).
LEICA_X70_MATRIX = [1379, -272, -83, 17, 1025, -18, 87, -293, 1230]
LEICA_X70_CHROMA = [1178, 6, 100, 1232]
LEICA_COLOR = (141, 128)
LEICA_WB_RED, LEICA_WB_BLUE = 754 / 732, 2138 / 2280
KEEP_MATRIX, KEEP_CHROMA, KEEP_CURVE, KEEP_LUMA, KEEP_SLOT = 1, 2, 4, 8, 16
HIGHLIGHT_LOWER = 64        # not a group: the film carries HIGHLIGHT TONE -1 (film_xt20.h)

# The X-T20 offers the films on keys inside the UI film enum (0..21), which its graph-board tests
# cover; its other recipes stay built and tested offline. The X100F offers all six, each behind its
# XPP_FILM_SIMS_ALLOW bit (bit i: FILMS[i]); the four after Classic Neg. take keys 24..27 (see
# SENTINEL_KEYS and the X100F port notes for the X100F static evidence on those keys).
MENU_FILMS = FILMS[:2]
MENU_FILMS_BY_TARGET = {'xt20-211': MENU_FILMS, 'x100f-212': FILMS}   # LEICA X is allow bit 6, key 28
# The added films' rows in the pickers, after PRO Neg. Std, per target (default: FILMS order). Keys, stored values
# and allow bits stay FILMS'; only the rows' places move. x100f-212: (Classic Negative, Nostalgic
# Negative, ETERNA, ETERNA BLEACH, then REALA ACE, LEICA X, Neutral; ACROS, MONOCHROME and SEPIA follow as stock).
PICKER_ORDER_BY_TARGET = {'x100f-212': ['classic-neg', 'nostalgic-neg', 'eterna', 'bleach-bypass', 'reala-ace',
                                        'leica-x', 'neutral']}

# Stock films both bodies have: X100VI stored value -> X-T20 matrix/chroma row.
SHARED = {0: 0, 3: 1, 1: 2, 11: 3, 12: 4, 13: 5}   # PROVIA VELVIA ASTIA PRO Neg Std/Hi CLASSIC CHROME

X_T20 = dict(firmware='xt20-211', matrix_rows=0x18fc900, chroma_rows=0x18fc3c8)
X_H1 = dict(firmware='xh1-215', slot_switch=0x1761784, selector=6, matrix_select=0x1ba4ef8,
            matrix_rows=0x1ba4600, chroma_rows=0x1ba40a0, tone_value=0x1ba4404, tone_keys=0x1ba4a64,
            tone_records=0x10db598, highlight_family=0x1ba30e4, luma_preset=0x1ba3e64)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def signed13(value):
    value &= 0x1fff
    return value - 0x2000 if value & 0x1000 else value


class Firmware:
    """A registered firmware: RAM image and configuration store. The store is the NAND
    partition image `store` bytes after the loader's DAT offset."""

    def __init__(self, firmware_id, store):
        from fujimod import recovery
        entry = registry.load(firmware_id)
        source = registry.source_path(entry).read_bytes()
        self.sha256 = sha(source)
        recipe = recovery.recipe(firmware_id)
        inverted = registry.invert(source)
        image = recovery.transform(inverted, recipe['plan'])
        self.ram = image.data
        # The loader (RAM address 0) is the first block of the partition image: its DAT offset
        # is the base.
        loader = next(item for item in image.manifest['layout'] if int(item['ram'], 16) == 0)
        if not loader['name'].startswith('loader') or not loader['source'].startswith('DAT '):
            raise ValueError('Loader section does not start the partition image')
        partition = int(loader['source'].split()[1].rstrip(';'), 16)
        self.store = inverted[partition + store:partition + store + 0x20000]

    def u16(self, address, count=1):
        return list(struct.unpack_from(f'<{count}H', self.ram, address))

    def u32(self, address, count=1):
        return list(struct.unpack_from(f'<{count}I', self.ram, address))

    def store_u16(self, ids):
        return [self.store[i] | self.store[i + 1] << 8 for i in ids]

    def matrix_row(self, table, row):
        return [signed13(v) for v in self.store_u16(self.u16(table + 18 * row, 9))]

    def read(self, address, size):
        return self.ram[address:address + size]

    def chroma_row(self, table, row):
        return [signed13(v) for v in self.store_u16(self.u16(table + 8 * row, 4))]


def xh1_eterna(h1):
    """ETERNA as the X-H1 2.15 builds it for stored value 18."""
    t = X_H1
    code = h1.ram[t['slot_switch']:t['slot_switch'] + 0x100]
    if struct.unpack_from('<3I', code, 8) != (0xe2411001, 0xe3510011, 0x979ff101):
        raise ValueError('X-H1 slot switch shape changed')
    case = struct.unpack_from('<I', code, 0x18 + 4 * 17)[0]           # stored 18 -> case index 17
    mov = struct.unpack_from('<I', h1.ram, case)[0]
    if mov & 0xfffff000 != 0xe3a03000:
        raise ValueError('X-H1 slot case 18 is not mov r3,#imm')
    slot = mov & 0xff
    selector = t['selector']
    row = h1.store[h1.u16(t['matrix_select'] + 2 * selector)[0]] - 1
    tone_values = {h1.store[h1.u16(t['tone_value'] + 2 * (16 * group + selector))[0]] for group in range(5)}
    if len(tone_values) != 1:
        raise ValueError('X-H1 ETERNA tone value depends on the dynamic-range group')
    tone_value, = tone_values
    keys = {h1.store[i] for i in h1.u16(t['tone_keys'] + 12 * (tone_value - 1), 6)}
    if len(keys) != 1:
        raise ValueError('X-H1 ETERNA tone key depends on the range')
    key, = keys
    count = struct.unpack_from('<I', h1.ram, t['tone_records'])[0]
    record = next(t['tone_records'] + 8 + 0x48 * i for i in range(count)
                  if struct.unpack_from('<I', h1.ram, t['tone_records'] + 8 + 0x48 * i)[0] == key)
    exponents = list(h1.ram[record + 4:record + 13])
    points = list(struct.unpack_from('<28H', h1.ram, record + 14))
    if exponents != STANDARD:
        raise ValueError('X-H1 ETERNA curve uses non-standard segments')
    family = h1.store[h1.u16(t['highlight_family'] + 2 * slot)[0]]
    preset = h1.store[h1.u16(t['luma_preset'] + 2 * slot)[0]]
    return dict(slot=slot, selector=selector, row=row, tone_value=tone_value, tone_key=key,
                matrix=h1.matrix_row(t['matrix_rows'], row), chroma=h1.chroma_row(t['chroma_rows'], row),
                points=points, highlight_family=family, luma_preset=preset)


def evaluate(exponents, points, x):
    widths = [2 ** e for e in exponents]
    x *= sum(widths)
    start = 0
    for i, width in enumerate(widths):
        if x < start + width or i == len(widths) - 1:
            s = (x - start) / width
            u = 1 - s
            p = points[3 * i:3 * i + 4]
            return u ** 3 * p[0] + 3 * u * u * s * p[1] + 3 * u * s * s * p[2] + s ** 3 * p[3]
        start += width


def fit_standard(target, segments=STANDARD):
    """Least-squares cubic pieces on the segments (exponents of their widths); ends sampled
    from target."""
    points, start = [round(target(0))], 0
    total = sum(2 ** e for e in segments)
    for e in segments:
        width = 2 ** e / total
        p0, p3 = points[-1], round(target(start + width))
        aa = ab = bb = ay = by = 0.0
        for j in range(1, 513):
            s = j / 513
            a, b = 3 * (1 - s) ** 2 * s, 3 * (1 - s) * s * s
            y = target(start + width * s) - (1 - s) ** 3 * p0 - s ** 3 * p3
            aa += a * a; ab += a * b; bb += b * b; ay += a * y; by += b * y
        det = aa * bb - ab * ab
        controls = [round((ay * bb - by * ab) / det), round((by * aa - ay * ab) / det)]
        points.extend([max(0, min(16383, v)) for v in controls] + [max(0, min(16383, p3))])
        start += width
    error = max(abs(evaluate(segments, points, j / 8192) - target(j / 8192)) for j in range(8193))
    return points, error


def x100vi_ui():
    """The X100VI's own UI resources of its five films (lib/films/ui_assets, the X70 port's
    extractor): its icons, and its English descriptions as one string per film slug with its
    native lines, Neutral's included."""
    from decomp.mods.lib.films import ui_assets
    _, data, cache = x100vi_streams()
    stream = (cache / 'stream-02b602bc.bin').read_bytes()
    icons, found = ui_assets.extract(registry.invert(data), stream, sha, bitmap_first=0)
    icons += x100vi_value_strips(stream)
    # ui_assets also extracts the ACROS films' descriptions, which the X-T20 does not add.
    descriptions = {slug: '\n'.join(line['text'].rstrip() for line in d['lines'])
                    for slug, d in zip(X100VI_ORDER, found)}
    return icons, dict(descriptions, neutral=NEUTRAL_DESCRIPTION, **{'leica-x': LEICA_DESCRIPTION})


def x100vi_value_strips(stream):
    """The X100VI's own I.Q. row value strips (150x42 GVFF) of its five films, read as ui_assets reads
    their picker and Q icons (catalog record, to the next distinct pointer)."""
    from decomp.mods.lib.films import ui_assets
    rows = [struct.unpack_from('<HHIQ', stream, ui_assets.CATALOG_OFFSET + 16 * i)
            for i in range(ui_assets.CATALOG_COUNT)]
    base = ui_assets.RESOURCE_BASE
    pointers = sorted({row[3] for row in rows if base <= row[3] < base + len(stream)})
    strips = []
    for profile, ident in enumerate(X100VI_VALUE):
        width, height, kind, pointer = rows[ident]
        end = next(p for p in pointers if p > pointer)
        blob = stream[pointer - base:end - base]
        if kind != 1 or blob[:4] != b'GVFF' or blob[8:12] != b'\x02\x00\x01\x00' or (width, height) != VALUE_SIZE:
            raise ValueError(f'X100VI value strip {ident:#x}: unexpected resource')
        strips.append(dict(style='value', profile=profile, source_resource=hex(0xff000000 + ident),
                           width=width, height=height, size=len(blob), sha256=sha(blob), blob=blob))
    return strips


def write_assets(icons):
    """out/icons.generated.c: the X100VI icons of the offered films, byte for byte, and
    out/film-provenance.json with their extents and hashes. Ignored output, as the X70 port's:
    no extracted bytes are committed, and the mod build needs the X100VI DAT."""
    lines = ['/* Generated by generate.py from the X100VI 1.31 DAT. Do not edit or commit. */', '']
    provenance = []
    offered = [f['slug'] for f in MENU_FILMS]
    every = [f['slug'] for f in FILMS]
    for icon in icons:
        film = X100VI_ORDER[icon['profile']]
        if film not in every:
            continue
        # Films past the X-T20's own exist on a target whose header allows them (the X100F's
        # XPP_FILM_SIMS_ALLOW bit, FILMS order); other builds compile exactly the X-T20's icons.
        gate = None if film in offered else every.index(film)
        if icon['style'] == 'value':
            # Value strips exist on VALUE_ICON_TARGETS only (their header defines the allow-list).
            gate = every.index(film)
        blob = icon['blob']
        if (icon['width'], icon['height']) != {**ICON_SIZES, 'value': VALUE_SIZE}[icon['style']]:
            raise ValueError(f"{film} {icon['style']}: unexpected size")
        name = f"film_sims_{film.replace('-', '_')}_{icon['style']}_gvff"
        if gate is not None:
            lines.append(f'#if defined(XPP_FILM_SIMS_ALLOW) && ((XPP_FILM_SIMS_ALLOW >> {gate}) & 1u)')
        lines.append(f'const unsigned char {name}[] __attribute__((aligned(4))) = {{')
        lines += ['    ' + ', '.join(f'0x{b:02x}' for b in blob[i:i + 16]) + ','
                  for i in range(0, len(blob), 16)]
        lines += ['};'] + (['#endif'] if gate is not None else []) + ['']
        provenance.append({'symbol': name, 'film': film,
                           **{k: v for k, v in icon.items() if k not in ('blob', 'resource', 'profile')}})
    ASSETS_DIR.mkdir(parents=True, exist_ok=True)
    (ASSETS_DIR / 'icons.generated.c').write_text('\n'.join(lines))
    (ASSETS_DIR / 'film-provenance.json').write_text(json.dumps(
        {'source': 'x100vi-131', 'icons': provenance}, indent=1) + '\n')


def x100vi_streams():
    """The X100VI DAT and its decoded streams in out/x100vi-cache, each checked against
    extract_x100vi's pinned hash (decoded again when missing or different)."""
    from tools.extract_x100vi import STREAMS
    from tools.firmware_lz import decompress
    source = registry.source_path(registry.load('x100vi-131'))
    data = source.read_bytes()
    cache = X100F / 'out/x100vi-cache'
    cache.mkdir(parents=True, exist_ok=True)
    inverted = None
    for offset, digest, _, _ in STREAMS[2:4] + [STREAMS[5]]:
        path = cache / f'stream-{offset:08x}.bin'
        if not path.exists() or sha(path.read_bytes()) != digest:
            inverted = inverted or data.translate(bytes(255 - i for i in range(256)))
            decoded, _ = decompress(inverted[offset:])
            if sha(decoded) != digest:
                raise ValueError('X100VI decoded hash mismatch')
            path.write_bytes(decoded)
    return source, data, cache


def x100vi_engine():
    from tools.extract_x100vi_film_engine import Image, recover
    source, data, cache = x100vi_streams()
    return recover(Image(source, cache)), sha(data)


def vector(matrix, chroma_store_order):
    return list(matrix) + list(chroma_store_order)


def x100vi_store_order(chroma):
    """X100VI builder order (CrCr, CrCb, CbCr, CbCb) -> X-T20 store order (d0, d1, o0, o1)."""
    return [chroma[0], chroma[3], chroma[1], chroma[2]]


@dataclass
class Reference:
    """What a body's stock films say, read from its own firmware."""
    inputs: dict                 # receipt inputs: name -> firmware sha256 (X100VI's is added)
    pairs: list                  # (X100VI stored value, body matrix + chroma vector) of films both have
    eterna: dict | None          # the body-less ETERNA of the X-H1, for bodies that lack ETERNA
    verify: Callable             # (recipes) -> None; raises when the body's data disagrees
    stock: list                  # per stock film: the body's resolved rows and curve (receipt)


@dataclass(frozen=True)
class Body:
    """A body a film port is generated for."""
    slug: str                    # prefix of the generated names (film_<slug>.h, <slug>_film_recipes)
    name: str                    # the body as the receipt names it (x-t20)
    firmware: str                # the registered firmware the generated files' headers name
    segments: tuple              # tone-curve segment exponents; the curve has 1 + 3 * len knots
    store: int                   # configuration store, offset from the loader's DAT offset
    films: list                  # the films the port adds, in recipe order
    c_out: Path                  # recipes
    json_out: Path               # receipt
    labels_out: Path             # names and descriptions of the stock-choice rows
    reference: Callable          # (Body) -> Reference
    icons: bool = False          # film rows carry the picker artwork of lib/films/<slug>-icons (XPP_ICON_WORD)
    calibrated: bool = False     # apply the X100F overrides only to its shared recipe table
    class_latches: bool = False  # recipes in the form of lib/film-engine/xp4/class-latches (film_xe4.h)

    @property
    def knots(self):
        return 1 + 3 * len(self.segments)


def xt20_reference(body):
    t20, h1 = Firmware('xt20-211', body.store), Firmware('xh1-215', body.store)
    eterna = xh1_eterna(h1)
    pairs = [(v, vector(t20.matrix_row(X_T20['matrix_rows'], row), t20.chroma_row(X_T20['chroma_rows'], row)))
             for v, row in SHARED.items()]
    pairs.append((18, vector(eterna['matrix'], eterna['chroma'])))

    def verify(recipes):
        # The X-H1's own ETERNA luma preset must equal the X100VI ETERNA bands it is taken from.
        e = recipes[0]
        packed = bytes(e['bounds']) + struct.pack('<5H', *[c & 0x7ff for c in e['corrections']]) + \
            struct.pack('<5H', *e['gains'])
        if packed not in h1.store:
            raise ValueError('X-H1 store lacks the X100VI ETERNA luma preset')
    return Reference(inputs=dict(xt20_211=t20.sha256, xh1_215=h1.sha256), pairs=pairs, eterna=eterna,
                     verify=verify, stock=[])


# X-T3 5.11 stock film path (addresses in the firmware image; the X-T3 research notes cite
# the disassembly). Stored value -> slot is film_slot_for_stored's switch, slot -> matrix
# selector is the switch of film_slot_to_matrix_row; slot 2 (stored 4, 7..10) depends on the
# profile and is not used by a film both bodies ship.
XT3_STORED_TO_SLOT = {0: 0, 1: 5, 2: 0, 3: 4, 4: 2, 5: 3, 6: 1, 7: 2, 8: 2, 9: 2, 10: 2, 11: 6, 12: 7,
                      13: 8, 14: 0xc, 15: 0xe, 16: 0xd, 17: 0xf, 18: 9}
XT3_SLOT_TO_SELECTOR = {0: 0, 1: 1, 3: 13, 4: 1, 5: 2, 6: 3, 7: 4, 8: 5, 9: 6, 10: 7, 11: 8, 12: 14,
                        13: 15, 14: 16, 15: 17}
XT3_TABLES = dict(matrix_ids=0x2201dc0,     # u16 store id per selector (profile+0x4a != 0x17)
                  matrix_rows=0x2201b90,    # 18 bytes: nine store ids, row = 1-based store byte
                  chroma_ids=0x2200aec,     # u16 store id per slot (profile+0x4a != 0x17)
                  chroma_rows=0x2200b34,    # 8 bytes: four store ids
                  tone_ids=0x22018e8,       # u16 store id per (tone class * 18 + selector)
                  curve_ids=0x2201618,      # u16 store id per ((tone - 1) * 6 + curve group)
                  luma_ids=0x230e7fc,       # u16 store id per slot (film_luma_band_build, profile+0x7d 0)
                  luma_edges=0x230e81c,     # 8 bytes: four store ids, row = 1-based store byte
                  luma_pairs=0x230e5f0)     # 20 bytes: store ids of five corrections, then five gains
XT3_TONE_CLASSES, XT3_SELECTORS, XT3_CURVE_GROUPS = 5, 18, 6
# Stored values both bodies have, in the X100VI's numbering (SHARED's), then ETERNA.
XT3_SHARED = [0, 3, 1, 11, 12, 13, 18]


def xt3_stock_curve(fw, curves, segments, stored):
    """(slot, selector, tone id, registry curve) of stored film value `stored`: the curve its
    store bytes name, found by an exact id scan (no fallback to record 0) on `segments`."""
    t = XT3_TABLES
    slot = XT3_STORED_TO_SLOT[stored]
    selector = XT3_SLOT_TO_SELECTOR[slot]
    byte = lambda store_id: fw.store[store_id]
    tone_ids = {byte(fw.u16(t['tone_ids'] + 2 * (c * XT3_SELECTORS + selector))[0])
                for c in range(XT3_TONE_CLASSES)}
    if len(tone_ids) != 1:
        raise ValueError(f'X-T3 stored {stored}: the tone id depends on the tone class')
    tone_id, = tone_ids
    curve_ids = {byte(fw.u16(t['curve_ids'] + 2 * ((tone_id - 1) * XT3_CURVE_GROUPS + g))[0])
                 for g in range(XT3_CURVE_GROUPS)}
    if len(curve_ids) != 1:
        raise ValueError(f'X-T3 stored {stored}: the curve id depends on the curve group')
    curve_id, = curve_ids
    curve = next((c for c in curves if c.id == curve_id), None)
    if curve is None:
        raise ValueError(f'X-T3 stored {stored}: curve {curve_id} is not in the registry')
    if curve != curve_registry.lookup(curves, curve_id) or curve.segments != tuple(segments):
        raise ValueError(f'X-T3 stored {stored}: curve {curve_id} does not match the registry reader')
    return slot, selector, tone_id, curve


def xt3_stock_film(fw, curves, segments, stored):
    """The X-T3's own processing of stored film value `stored`, from its store and tables."""
    t = XT3_TABLES
    slot, selector, tone_id, curve = xt3_stock_curve(fw, curves, segments, stored)
    matrix_id = fw.store[fw.u16(t['matrix_ids'] + 2 * selector)[0]]
    chroma_id = fw.store[fw.u16(t['chroma_ids'] + 2 * slot)[0]]
    if not 1 <= matrix_id <= 0x1f or not 1 <= chroma_id <= 0xf:
        raise ValueError(f'X-T3 stored {stored}: matrix row {matrix_id} or chroma row {chroma_id} is bypassed')
    return dict(stored=stored, slot=slot, selector=selector, matrix_id=matrix_id, chroma_id=chroma_id,
                tone_id=tone_id, curve_id=curve.id, matrix=fw.matrix_row(t['matrix_rows'], matrix_id - 1),
                chroma=fw.chroma_row(t['chroma_rows'], chroma_id - 1), knots=list(curve.knots),
                luma_bands=xt3_stock_luma(fw, slot))


def xt3_stock_luma(fw, slot):
    """The luma bands film_luma_band_build (0x1d760f8) gives `slot` in the normal band mode."""
    t = XT3_TABLES
    row = fw.store[fw.u16(t['luma_ids'] + 2 * slot)[0]]
    if not 1 <= row <= 0x17:
        raise ValueError(f'X-T3 slot {slot}: luma row {row} is bypassed')
    values = fw.store_u16(fw.u16(t['luma_pairs'] + 20 * (row - 1), 10))
    return dict(bounds=[fw.store[i] for i in fw.u16(t['luma_edges'] + 8 * (row - 1), 4)],
                corrections=[(v & 0x7ff) - ((v & 0x400) << 1) for v in values[:5]], gains=values[5:])


def xt3_reference(body):
    fw = Firmware('xt3-511', body.store)
    curves = curve_registry.read_registry(fw.read)
    stock = [xt3_stock_film(fw, curves, body.segments, stored) for stored in XT3_SHARED]
    pairs = [(s['stored'], vector(s['matrix'], s['chroma'])) for s in stock]
    return Reference(inputs=dict(xt3_511=fw.sha256), pairs=pairs, eterna=None, verify=lambda recipes: None,
                     stock=stock)


# The X-T3 ships ETERNA, so only the X100VI's other four films and Neutral are added. Values
# are the extra film_choice_key numbers of lib/films' shared choice (keys from 0x20): the stock
# film stays PROVIA, so no stored value is spent.
XT3_FILMS = [
    dict(slug='classic-neg', name='Classic Neg.', value=0x20, source='x100vi', x100vi=19,
         label='CLASSIC Neg.'),
    dict(slug='bleach-bypass', name='Bleach Bypass', value=0x21, source='x100vi', x100vi=20,
         label='ETERNA BLEACH BYPASS'),
    dict(slug='nostalgic-neg', name='Nostalgic Neg.', value=0x22, source='x100vi', x100vi=21,
         label='NOSTALGIC Neg.'),
    dict(slug='reala-ace', name='REALA ACE', value=0x23, source='x100vi', x100vi=22,
         label='REALA ACE'),
    dict(slug='neutral', name='Neutral', value=0x24, source='identity', label='Neutral', tone='linear'),
]


# X-T4 2.12 stock film path. Stored values are the
# X100VI's numbering (MODE_FSIM). film_slot_for_stored's switch is the X-T3's with two more cases,
# stored 19 (Classic Neg.) -> slot 10 and 20 (Bleach Bypass) -> 11, and the slot -> matrix class
# switch (film_slot_to_matrix_row) keeps the X-T3's entries for slots 10 and 11 (lib/films/xt4's
# test_body_constants.py decodes the first). Where the X-T3's tables hold u16 store ids, the
# X-T4's hold u32 store offsets; the store byte at one names a 1-based row, and a row's offsets
# name the store halfwords of its coefficients.
XT4_STORED_TO_SLOT = {**XT3_STORED_TO_SLOT, 19: 10, 20: 11}
XT4_TABLES = dict(matrix_ids=0x25afd70,     # u32 store offset per matrix class (profile+0x4a != 0x17)
                  matrix_rows=0x25af914,    # 36 bytes: nine u32 store offsets, row = 1-based store byte
                  chroma_ids=0x25ad5e0,     # u32 store offset per slot
                  chroma_rows=0x25ad670,    # 16 bytes: four u32 store offsets (record 15 is all zero)
                  luma_ids=0x26f5adc,       # u32 store offset per slot (film_luma_band_build, profile+0x7d 0)
                  luma_edges=0x26f5b1c,     # 16 bytes: four u32 store offsets, row = 1-based store byte
                  luma_pairs=0x26f5684)     # 40 bytes: u32 store offsets of five corrections, then five gains
# Stored values both bodies have: the X-T3's, then Classic Neg. and Bleach Bypass.
XT4_SHARED = [*XT3_SHARED, 19, 20]


def xt4_stock_film(fw, stored):
    """The X-T4's own matrix and chroma rows of stored film value `stored`, from its store and tables."""
    t = XT4_TABLES
    slot = XT4_STORED_TO_SLOT[stored]
    selector = XT3_SLOT_TO_SELECTOR[slot]
    matrix_id = fw.store[fw.u32(t['matrix_ids'] + 4 * selector)[0]]
    chroma_id = fw.store[fw.u32(t['chroma_ids'] + 4 * slot)[0]]
    if not 1 <= matrix_id <= 0x1f or not 1 <= chroma_id < 0xf:
        raise ValueError(f'X-T4 stored {stored}: matrix row {matrix_id} or chroma row {chroma_id} is bypassed')
    matrix = [signed13(v) for v in fw.store_u16(fw.u32(t['matrix_rows'] + 36 * (matrix_id - 1), 9))]
    chroma = [signed13(v) for v in fw.store_u16(fw.u32(t['chroma_rows'] + 16 * (chroma_id - 1), 4))]
    return dict(stored=stored, slot=slot, selector=selector, matrix_id=matrix_id, chroma_id=chroma_id,
                matrix=matrix, chroma=chroma)


# The X-S10 3.11's own film tables (film_matrix_row_read 0x2138d3c and the chroma pair 0x2132be8 and
# 0x2132c5c, masked-shape matches of the X-T4 routines that read XT4_TABLES). The X-S10 has no
# alternate matrix table for profile+0x4a == 0x17; the normal path is the X-T4's.
XS10_TABLES = dict(matrix_ids=0x2655bbc, matrix_rows=0x2655760, chroma_ids=0x265342c, chroma_rows=0x265347c,
                   # film_luma_band_build 0x2133278 (the X-T4's 0x2086720): 0x2133464, 0x21334c0, 0x21334d8.
                   luma_ids=0x2797ae4, luma_edges=0x2797b24, luma_pairs=0x279768c)
# The X-E4 2.01's own film tables (the addresses lib/films/picker/xpro3-200-xp4/generate_xe4.py reads its
# X-E4 stock rows through, from film_matrix_row_read 0x1ff34b0 and the chroma pair of the X-E4
# image), like the X-S10's through the X-T4 film path.
XE4_TABLES = dict(matrix_ids=0x24edeb0, matrix_rows=0x24eda54, chroma_ids=0x24eb720, chroma_rows=0x24eb770)


def stock_film(fw, tables, stored):
    """xt4_stock_film on another X-T4-family body's tables."""
    slot = XT4_STORED_TO_SLOT[stored]
    selector = XT3_SLOT_TO_SELECTOR[slot]
    matrix_id = fw.store[fw.u32(tables['matrix_ids'] + 4 * selector)[0]]
    chroma_id = fw.store[fw.u32(tables['chroma_ids'] + 4 * slot)[0]]
    if not 1 <= matrix_id <= 0x1f or not 1 <= chroma_id < 0xf:
        raise ValueError(f'stored {stored}: matrix row {matrix_id} or chroma row {chroma_id} is bypassed')
    matrix = [signed13(v) for v in fw.store_u16(fw.u32(tables['matrix_rows'] + 36 * (matrix_id - 1), 9))]
    chroma = [signed13(v) for v in fw.store_u16(fw.u32(tables['chroma_rows'] + 16 * (chroma_id - 1), 4))]
    return dict(stored=stored, slot=slot, selector=selector, matrix_id=matrix_id, chroma_id=chroma_id,
                matrix=matrix, chroma=chroma)


def stock_luma(fw, tables, stored):
    """The luma bands film_luma_band_build gives an X-T4-family body's stored film in the normal band mode. Row 0
    (CLASSIC Neg.) is no row: the routine writes neutral bands."""
    row = fw.store[fw.u32(tables['luma_ids'] + 4 * XT4_STORED_TO_SLOT[stored])[0]]
    if not row:
        return dict(bounds=[0] * 4, corrections=[0] * 5, gains=[256] * 5)
    if row > 0x17:
        raise ValueError(f'stored {stored}: luma row {row} is bypassed')
    values = fw.store_u16(fw.u32(tables['luma_pairs'] + 40 * (row - 1), 10))
    return dict(bounds=[fw.store[i] for i in fw.u32(tables['luma_edges'] + 16 * (row - 1), 4)],
                corrections=[(v & 0x7ff) - ((v & 0x400) << 1) for v in values[:5]], gains=values[5:])


def xs10_shares_xt4_films(body):
    """The X-S10 3.11 uses lib/films/xt4's recipes and card-film bases: every stock film both bodies ship has
    the same matrix and chroma rows and luma bands on the X-S10 as on the X-T4, so the recipes, mapped against
    those rows, are the same. Refused when one differs."""
    xt4, xs10 = Firmware('xt4-212', body.store), Firmware('xs10-311', body.store)
    for stored in XT4_SHARED:
        if any(read(xt4, XT4_TABLES, stored) != read(xs10, XS10_TABLES, stored) for read in (stock_film, stock_luma)):
            raise ValueError(f'X-S10 stored film {stored} differs from the X-T4\'s: lib/films/xt4 recipes do not apply')


def xe4_shares_xt4_films(body):
    """The X-E4 2.01 uses lib/films/xt4's recipes: every stock film both bodies ship has the same
    matrix and chroma rows on the X-E4 as on the X-T4, so the recipes, mapped against those rows,
    are the same. Refused when one differs."""
    xt4, xe4 = Firmware('xt4-212', body.store), Firmware('xe4-201', body.store)
    for stored in XT4_SHARED:
        if stock_film(xt4, XT4_TABLES, stored) != stock_film(xe4, XE4_TABLES, stored):
            raise ValueError(f'X-E4 stored film {stored} differs from the X-T4\'s: lib/films/xt4 recipes do not apply')


def xt4_reference(body):
    fw = Firmware('xt4-212', body.store)
    stock = [xt4_stock_film(fw, stored) for stored in XT4_SHARED]
    pairs = [(s['stored'], vector(s['matrix'], s['chroma'])) for s in stock]
    # No stock curve entries: the X-T4 selects its curves through the channel31 chain, which the
    # added films do not reach yet (lib/films/xt4 processing.c).
    return Reference(inputs=dict(xt4_212=fw.sha256), pairs=pairs, eterna=None, verify=lambda recipes: None,
                     stock=[])


# The X-T4 ships ETERNA, Classic Neg. and Bleach Bypass, so the X100VI's Nostalgic Neg. and REALA
# ACE and Neutral are added, on film_choice_key 0x20 up (lib/films/three-film-choice FILM_BODY_FIRST).
XT30II_FILMS = [
    dict(slug='nostalgic-neg', name='Nostalgic Neg.', value=0x20, source='x100vi', x100vi=21,
         label='NOSTALGIC Neg.'),
    dict(slug='reala-ace', name='REALA ACE', value=0x21, source='x100vi', x100vi=22,
         label='REALA ACE'),
    dict(slug='neutral', name='Neutral', value=0x22, source='identity', label='Neutral'),
]
XT4_FILMS = [
    *XT30II_FILMS,
    dict(slug='positive-film', name='Positive Film', value=0x23, source='authored', label='Positive Film',
         recipe='xt4/positive_film.json', description='Saturated contrast,\ngreat with flash'),
]

# X-T30 II 2.04: read from its own matrix/chroma builders, not another body's tables.
XT30II_TABLES = dict(matrix_ids=0x258fd68, matrix_rows=0x258f90c,
                     chroma_ids=0x258d5d8, chroma_rows=0x258d628)


def xt30ii_reference(body):
    fw = Firmware('xt30ii-204', body.store)
    if fw.store[0x202:0x204] != b'\x55\xaa':
        raise ValueError('X-T30 II parameter-store signature differs')
    stock = []
    for stored in XT4_SHARED:
        slot = XT4_STORED_TO_SLOT[stored]
        selector = XT3_SLOT_TO_SELECTOR[slot]
        matrix_id = fw.store[fw.u32(XT30II_TABLES['matrix_ids'] + 4 * selector)[0]]
        chroma_id = fw.store[fw.u32(XT30II_TABLES['chroma_ids'] + 4 * slot)[0]]
        if not 1 <= matrix_id <= 0x1f or not 1 <= chroma_id < 0xf:
            raise ValueError(f'X-T30 II stored {stored}: bypassed matrix/chroma row')
        matrix = [signed13(v) for v in fw.store_u16(fw.u32(
            XT30II_TABLES['matrix_rows'] + 36 * (matrix_id - 1), 9))]
        chroma = [signed13(v) for v in fw.store_u16(fw.u32(
            XT30II_TABLES['chroma_rows'] + 16 * (chroma_id - 1), 4))]
        stock.append(dict(stored=stored, slot=slot, selector=selector,
                          matrix_id=matrix_id, chroma_id=chroma_id, matrix=matrix, chroma=chroma))
    pairs = [(s['stored'], vector(s['matrix'], s['chroma'])) for s in stock]
    return Reference(inputs=dict(xt30ii_204=fw.sha256), pairs=pairs, eterna=None,
                     verify=lambda recipes: None, stock=[])


BODIES = {
    'xt20': Body(slug='xt20', name='x-t20', firmware='X-T20 2.11, X-H1 2.15 and X100VI 1.31',
                 segments=tuple(STANDARD), store=0xa0000, films=FILMS,
                 c_out=ROOT / 'decomp/mods/lib/films/xt20/films.generated.c',
                 json_out=JSON_OUT,
                 labels_out=ROOT / 'decomp/mods/lib/films/xt20-choice/include/film_labels_xt20.generated.c',
                 reference=xt20_reference, icons=True, calibrated=True),
    'xt3': Body(slug='xt3', name='x-t3', firmware='X-T3 5.11 and X100VI 1.31',
                segments=(3, 3, 4, 5, 6, 6, 6, 7, 6, 6), store=0xa0000, films=XT3_FILMS,
                c_out=ROOT / 'decomp/mods/lib/films/xt3/films.generated.c',
                json_out=ROOT / 'decomp/mods/lib/films/xt3/films.generated.json',
                labels_out=ROOT / 'decomp/mods/lib/films/xt3-choice/include/film_labels_xt3.generated.c',
                reference=xt3_reference, icons=True),
    # The X-T30 II uses its own channel31 curve builder and does not ship Positive Film.
    'xt30ii': Body(slug='xt30ii', name='x-t30-ii', firmware='X-T30 II 2.04 and X100VI 1.31',
                   segments=(3, 3, 4, 5, 6, 6, 6, 7, 6, 6), store=0xa0000, films=XT30II_FILMS,
                   c_out=ROOT / 'decomp/mods/lib/films/picker/xt30ii-204/films.generated.c',
                   json_out=ROOT / 'decomp/mods/lib/films/picker/xt30ii-204/films.generated.json',
                   labels_out=ROOT / 'decomp/mods/lib/films/picker/include/xt30ii-204/film_labels_xt30ii.generated.c',
                   reference=xt30ii_reference, icons=True, class_latches=True),
    # The rows carry lib/films/xt4-icons' artwork; no X100F calibration.
    'xt4': Body(slug='xt4', name='x-t4', firmware='X-T4 2.12 and X100VI 1.31',
                segments=(3, 3, 4, 5, 6, 6, 6, 7, 6, 6), store=0xa0000, films=XT4_FILMS,
                c_out=ROOT / 'decomp/mods/lib/films/xt4/films.generated.c',
                json_out=ROOT / 'decomp/mods/lib/films/xt4/films.generated.json',
                labels_out=ROOT / 'decomp/mods/lib/films/three-film-choice/include/film_labels_xt4.generated.c',
                reference=xt4_reference, icons=True),
}


def leica_baked():
    """The old LEICAX recipe's Color +2 and AUTO WB R+1 B-2 folded into the pass-3 matrix and chroma (recipe order)."""
    columns = (LEICA_WB_RED, 1.0, LEICA_WB_BLUE)
    matrix = [round(LEICA_X70_MATRIX[3 * row + col] * columns[col]) for row in range(3) for col in range(3)]
    chroma = [v * LEICA_COLOR[0] // LEICA_COLOR[1] for v in LEICA_X70_CHROMA]
    return matrix, chroma


def leica_recipe(film):
    """LEICA X: no firmware input. The groups it keeps (tone curve, luma bands, Highlight/Shadow family) are the
    stock Classic Chrome slot's; the matrix and chroma are the film's own with the recipe baked in, and it carries
    HIGHLIGHT TONE -1."""
    matrix, (a, b, c, d) = leica_baked()
    return dict(matrix=matrix, chroma=[a, d, b, c], points=[0] * 28, highlight_family=0,
                curve_error_u14=0, luma=0, bounds=[0, 0, 0, 0], corrections=[0] * 5, gains=[256] * 5,
                keep=KEEP_CURVE | KEEP_LUMA | KEEP_SLOT | HIGHLIGHT_LOWER, base=film['base'])


def apply_calibration(receipt):
    """Replace the mapped recipe groups of the films calibrated_films.json names (matrix, chroma, tone slots);
    every other field and film stays the generator's. A film given `points` only uses one curve."""
    calibrated = json.loads(CALIBRATED.read_text())['films']
    by_slug = {r['slug']: r for r in receipt['films']}
    for film in calibrated:
        recipe = by_slug[film['slug']]
        if len(film['matrix']) != 9 or len(film['chroma']) != 4 or any(
                len(film.get(k, [0] * 28)) != 28 for k in ('points', 'points2', 'points3')):
            raise ValueError(f"{film['slug']}: calibrated recipe has the wrong shape")
        if any(not -4096 <= v <= 4095 for v in film['matrix'] + film['chroma']):
            raise ValueError(f"{film['slug']}: calibrated coefficient outside the 13-bit range")
        if any(not 0 <= v <= 16383 for k in ('points', 'points2', 'points3') for v in film.get(k, [])):
            raise ValueError(f"{film['slug']}: calibrated point outside u14")
        for k in ('points2', 'points3', 'calibrated'):    # popped so a second application keeps the key order
            recipe.pop(k, None)
        recipe.update({k: list(film[k]) for k in ('matrix', 'chroma', 'points', 'points2', 'points3') if k in film})
        recipe['curve_error_u14'] = 0
        recipe['calibrated'] = film['method']
    return receipt


def generate(body):
    ref = body.reference(body)
    engine, x100vi_sha = x100vi_engine()
    films = engine['films']
    eterna = ref.eterna
    # Calibration pairs: the films both bodies have (shared stock films, plus ETERNA).
    pairs = [(vector(films[v]['colour_matrix']['coefficients']['q10'],
                     x100vi_store_order(films[v]['chroma_matrix']['coefficients']['q10_builder_order'])), target)
             for v, target in ref.pairs]
    offset = [sum(t[i] - v[i] for v, t in pairs) / len(pairs) for i in range(13)]
    loo = []
    for k in range(len(pairs)):
        rest = [p for j, p in enumerate(pairs) if j != k]
        o = [sum(t[i] - v[i] for v, t in rest) / len(rest) for i in range(13)]
        v, t = pairs[k]
        loo.append([abs(v[i] + o[i] - t[i]) for i in range(13)])
    calibration = dict(method=f'x100vi + mean({body.name} - x100vi) over shared films'
                       + (' and X-H1 ETERNA' if eterna else ' and ETERNA'),
                       offset=[round(o, 1) for o in offset],
                       leave_one_out_mean_abs=dict(matrix=round(sum(sum(r[:9]) for r in loo) / (9 * len(loo)), 1),
                                                   chroma=round(sum(sum(r[9:]) for r in loo) / (4 * len(loo)), 1)))
    recipes, source_segments = [], {}
    for film in body.films:
        recipe = dict(slug=film['slug'], name=film['name'], value=film['value'], source=film['source'])
        if film['source'] == 'xh1':
            recipe.update(matrix=eterna['matrix'], chroma=eterna['chroma'], points=eterna['points'],
                          highlight_family=eterna['highlight_family'], curve_error_u14=0,
                          xh1=dict((k, eterna[k]) for k in ('slot', 'selector', 'row', 'tone_value', 'tone_key',
                                                            'luma_preset')))
            bands = films[18]['luma_bands'][0]
        elif film['source'] == 'x100vi':
            source = films[film['x100vi']]
            v = vector(source['colour_matrix']['coefficients']['q10'],
                       x100vi_store_order(source['chroma_matrix']['coefficients']['q10_builder_order']))
            mapped = [max(-4096, min(4095, round(v[i] + offset[i]))) for i in range(13)]
            ids = source['tone'][0]['curve_ids_by_remap_slot'][0]
            curves = [engine['curves'][i] for i in ids]
            source_segments[film['slug']] = {tuple(k['segment_exponents']) for k in curves}
            # One fit per tone slot, in the X100VI curve order: R, G, B, as the X-T20's slots measure.
            fits = [fit_standard(lambda x, k=k: evaluate(k['segment_exponents'], k['points_u14'], x),
                                 body.segments) for k in curves]
            points, error = fits[0]
            recipe.update(matrix=mapped[:9], chroma=mapped[9:], points=points, highlight_family=0,
                          curve_error_u14=round(max(e for _, e in fits), 3), x100vi_curve_ids=list(ids))
            if len(set(ids)) > 1:
                recipe.update(points2=fits[1][0], points3=fits[2][0])
            bands = source['luma_bands'][0]
        elif film['source'] == 'authored':
            # A hand-authored look: its matrix, chroma, knots and luma bands are the input.
            authored = json.loads((HERE.parents[1] / film['recipe']).read_text())
            authored.pop('provenance')
            recipe.update(authored, curve_error_u14=0)
            recipes.append(recipe)
            continue
        elif film['source'] == 'x70cc':
            recipe.update(leica_recipe(film))
            recipes.append(recipe)
            continue
        elif film.get('tone') == 'linear':
            points, error = fit_standard(lambda x: 16383 * x, body.segments)
            recipe.update(matrix=[1024, 0, 0, 0, 1024, 0, 0, 0, 1024], chroma=NEUTRAL_CHROMA, points=points,
                          highlight_family=0, curve_error_u14=round(error, 3))
            bands = None
        else:
            # Identity color on PROVIA's tone. These slots carry the output transfer, so a linear
            # curve rendered Neutral about two stops dark on the X-T20 (cap5 camera audit, 2026-11-18).
            ids = films[NEUTRAL_TONE]['tone'][0]['curve_ids_by_remap_slot'][0]
            curves = [engine['curves'][i] for i in ids]
            fits = [fit_standard(lambda x, k=k: evaluate(k['segment_exponents'], k['points_u14'], x),
                                 body.segments) for k in curves]
            recipe.update(matrix=[1024, 0, 0, 0, 1024, 0, 0, 0, 1024], chroma=NEUTRAL_CHROMA, points=fits[0][0],
                          highlight_family=0, curve_error_u14=round(max(e for _, e in fits), 3),
                          x100vi_curve_ids=list(ids))
            if len(set(ids)) > 1:
                recipe.update(points2=fits[1][0], points3=fits[2][0])
            bands = None
        if bands and bands['enabled']:
            recipe.update(luma=1, bounds=list(bands['boundaries']['raw']),
                          corrections=list(bands['values']['corrections']),
                          gains=list(bands['values']['gains_x256']))
        else:
            recipe.update(luma=0, bounds=[0, 0, 0, 0], corrections=[0] * 5, gains=[256] * 5)
        recipes.append(recipe)
    ref.verify(recipes)
    receipt = dict(schema=f'{body.slug}-film-recipes-v1', inputs=dict(ref.inputs, x100vi_131=x100vi_sha),
                   calibration=calibration, films=recipes)
    if ref.stock:
        receipt['curve'] = dict(segments=list(body.segments), knots=body.knots)
        receipt['stock'] = [stock_entry(body, s, films, engine) for s in ref.stock]
        # Films whose X100VI curves are not on the body's segments are refit to them (their
        # curve_error_u14); the segments they were authored on show what the refit gives up.
        receipt['source_segments'] = {slug: sorted(list(v) for v in found) for slug, found in source_segments.items()
                                      if found != {tuple(body.segments)}}
    # The X100F's hand-derived calibration overrides (calibrated_films.json), applied to the
    # mapped recipes; a body with no overrides keeps its recipes as generated.
    return apply_calibration(receipt) if body.calibrated else receipt


def stock_entry(body, stock, films, engine):
    """A stock film of the body with its curve, and how the X100VI's own curve of that film
    refits onto the body's segments against it (max |difference| in u14 over the input)."""
    ids = films[stock['stored']]['tone'][0]['curve_ids_by_remap_slot'][0]
    k = engine['curves'][ids[0]]
    points, fit_error = fit_standard(lambda x: evaluate(k['segment_exponents'], k['points_u14'], x), body.segments)
    difference = max(abs(evaluate(body.segments, points, j / 4096) - evaluate(body.segments, stock['knots'], j / 4096))
                     for j in range(4097))
    return dict(stock, x100vi_refit_error_u14=round(fit_error, 3), x100vi_vs_stock_u14=round(difference, 1))


def render_class_latches(receipt, body):
    """The recipes as struct xe4_film_recipe, each on PROVIA's slot and replacing every group."""
    nums = lambda values: ', '.join(str(v) for v in values)
    lines = [f'/* Generated by generate.py from the registered {body.firmware}',
             ' * firmware. Do not edit. */', f'#include "film_{body.slug}.h"', '',
             f'const struct xe4_film_recipe {body.slug}_film_recipes[{body.slug.upper()}_FILM_COUNT] = {{']
    for r in receipt['films']:
        if r['highlight_family'] or 'keep' in r:
            raise ValueError(f"{r['slug']}: this form has no Highlight/Shadow family and no kept groups here")
        lines += [f"    /* {r['name']} ({r['source']}) */", f"    {{ .key = {r['value']}, .luma = {r['luma']},"
                  f" .channels = {int('points2' in r)}, .segments = {{ {nums(body.segments)} }},",
                  f"      .bounds = {{ {nums(r['bounds'])} }},"]
        lines += [f"      .{name} = {{ {nums(r[name])} }}," for name in
                  ('matrix', 'chroma', 'corrections', 'gains', 'points', 'points2', 'points3') if name in r]
        lines.append('    },')
    return '\n'.join([*lines, '};', ''])


def render_c(receipt, body):
    if body.class_latches:
        return render_class_latches(receipt, body)
    lines = [f'/* Generated by generate.py from the registered {body.firmware}',
             f' * firmware. Do not edit. */', f'#include "film_{body.slug}.h"', '',
             f'const struct {body.slug}_film_recipe {body.slug}_film_recipes[{body.slug.upper()}_FILM_COUNT] = {{']
    for r in receipt['films']:
        nums = lambda values: ', '.join(str(v) for v in values)
        lines.append(f"    /* {r['name']} ({r['source']}) */")
        channels = 'points2' in r
        lines.append(f"    {{ {r['value']}, {r['highlight_family']}, {r['luma']}, {int(channels)}, {{ {nums(r['bounds'])} }},")
        lines.append(f"      {{ {nums(r['matrix'])} }},")
        lines.append(f"      {{ {nums(r['chroma'])} }},")
        lines.append(f"      {{ {nums(r['corrections'])} }}, {{ {nums(r['gains'])} }},")
        tail = f", .keep = {r['keep']}, .base = {r['base']} }}," if 'keep' in r else ' },'
        lines.append(f"      {{ {nums(r['points'])} }}" + (',' if channels else tail))
        if channels:
            lines.append(f"      {{ {nums(r['points2'])} }},")
            lines.append(f"      {{ {nums(r['points3'])} }} }},")
    lines += ['};', '']
    return '\n'.join(lines)


# Selection data. The stock tables are copied from the X-T20 image with the added films
# appended, and card words repoint the stock headers at the copies (as lib/menu/xpp
# repoints the Fn and Q lists). Everything is data: no mod code runs to select a film.
#
# Conversion rows {c0 stored, c1, c2 stored, c3 remote code}, indexed by menu key. The X-H1
# adds ETERNA as {18, 15, 18, 16}: c1 and c3 continue their numbering (c3 is the remote
# film code, ETERNA 16 ... REALA ACE 20 as on later bodies). Neutral has no remote code.
KEY_FIRST = 20                    # stock keys end at 19
# The UI film enum has 22 values (keys 0..21): stock's autoset check (ui_film_sim_val) treats
# 22 and 23, the enum's count and invalid sentinels, as an error, which posts system code
# 0xa094 and stalls the next still. The added films skip them; 22 and 23 stay NONE rows.
# X100F 2.12: that check (0xb56960: `sub r3, r3, #0x16; uxtb; cmp r3, #1; bhi`) rejects exactly
# 22 and 23, so keys 24 up pass it.
SENTINEL_KEYS = (22, 23)


def menu_keys(films):
    return [k for k in range(KEY_FIRST, KEY_FIRST + 9) if k not in SENTINEL_KEYS][:len(films)]


def menu_films(firmware_id):
    return MENU_FILMS_BY_TARGET.get(firmware_id, MENU_FILMS)


KEYS = menu_keys(MENU_FILMS)
C1_FIRST = 15
REMOTE = [16, 17, 18, 19, 20, None, 21]
NONE = 0x7ffffffe
END = 0xffff
INSERT_AFTER = 12                 # PRO Neg. Std: the last stock colour film in the pickers
CLASSIC_CHROME = 13               # stored value whose availability flags the added films copy

# Resource words of an added row (48-byte records, menu-system.md): the neighbouring
# stock row's page title, then the film's name (an lib/menu/xpp XPP_MENU_TEXT word)
# where stock rows carry the name message, and its description (word 3; one multi-line
# message object, as stock's) where stock rows carry one. Word 4 is an icon: the X100VI's
# own 36x36 picker icon where stock rows carry a 36x36 film icon, its 80x48 Q value icon in
# the Q list, copied byte for byte into out/icons.generated.c (write_assets) and drawn by
# stock code through xpp-icons.
ROLES = {'recmenu_fsim': {2: 'name', 3: 'description', 4: 'picker'},
         'fn_fsim': {2: 'name', 3: 'description', 4: 'picker'},
         'csave_fsim': {2: 'name', 3: 'description', 4: 'picker'}, 'quickmenu_fsim': {4: 'q'},
         'bkt_fsim1': {2: 'name'}, 'bkt_fsim2': {2: 'name'}, 'bkt_fsim3': {2: 'name'}}

# (header, rows, resources, child symbols by key, card-word headers sharing the lists)
PICKERS = [
    ('recmenu_fsim', ['recmenu_fsim_table', 'recmenu_fsim_alt_table'],
     {15: 'recmenu_fsim_acros_table', 7: 'recmenu_fsim_mono_table'}),
    ('fn_fsim', ['fn_fsim_table'], {15: 'fn_fsim_acros_table', 7: 'fn_fsim_mono_table'}),
    ('csave_fsim', ['csave_fsim_table'], {15: 'csave_fsim_acros_table', 7: 'csave_fsim_mono_table'}),
    ('quickmenu_fsim', ['quickmenu_fsim_table'], {}),
    ('bkt_fsim1', ['bkt_fsim1_table'], {}),
    ('bkt_fsim2', ['bkt_fsim2_table'], {}),
    ('bkt_fsim3', ['bkt_fsim3_table'], {}),
]
AVAIL = [('film_avail_record', 0x1d4), ('film_bracket1_avail_record', 0x1d9),
         ('film_bracket2_avail_record', 0x1da), ('film_bracket3_avail_record', 0x1db)]
# Per target: the film-simulation setting codes (conversion-table indices) and the availability
# properties, which the X100F numbers 2 higher (X100F research notes ). The availability
# entries are found by property, so their indices follow (X100F 27, 109, 110, 111).
FILM_CODES = {
    'xt20-211': dict(film=(0x1d4, 0x1d5, 0x1d6), bracket=(0x1d9, 0x1da, 0x1db, 0x1dc, 0x1dd, 0x1de), avail=AVAIL,
                     avail_row=28),
    'x100f-212': dict(film=(0x1d6, 0x1d7, 0x1d8), bracket=(0x1db, 0x1dc, 0x1dd, 0x1de, 0x1df, 0x1e0),
                      avail=[('film_avail_record', 0x1d6), ('film_bracket1_avail_record', 0x1db),
                             ('film_bracket2_avail_record', 0x1dc), ('film_bracket3_avail_record', 0x1dd)],
                      avail_row=12),   # X100F availability rows: value + 8 flag bytes (X-T20 + 24)
}


def target_symbols(firmware_id='xt20-211'):
    path = TARGET.parent / f'{firmware_id}.json'
    return {k: int(v, 16) for k, v in json.loads(path.read_text())['symbols'].items()}


def added_icon_word(firmware_id, slug, style):
    if firmware_id == 'x100f-212':
        # lib/films/xt20-icons supplies these stock-format art records on both bodies.
        return f'XPP_ICON_WORD(film_xt20_{slug}_{"badge" if style == "value" else style}_icon)'
    return f'XPP_ICON_WORD(film_sims_{slug}_{style}_icon)'


def menu_data(t20, firmware_id='xt20-211'):
    sym = target_symbols(firmware_id)
    codes = FILM_CODES[firmware_id]
    films = menu_films(firmware_id)
    keys = menu_keys(films)
    u32 = lambda a, n=1: list(struct.unpack_from(f'<{n}I', t20.ram, a))
    i32 = lambda a, n=1: list(struct.unpack_from(f'<{n}i', t20.ram, a))
    pointers = sym['setp_conv_tables']
    out = dict(conversions=[], avail=[], pickers=[], films=films, keys=keys)
    for name, props, remote in (('film_conv_table', codes['film'], True),
                                ('film_bracket_conv_table', codes['bracket'], False)):
        base = sym[name]
        if any(u32(pointers + 4 * p)[0] != base for p in props):
            raise ValueError(f'{name} is not the conversion table of {props}')
        rows = []
        while (row := i32(base + 16 * len(rows), 4)) != [END] * 4:
            rows.append(row)
        if len(rows) != KEY_FIRST:
            raise ValueError(f'{name} has {len(rows)} keys')
        for key in range(KEY_FIRST, keys[-1] + 1):
            if key in SENTINEL_KEYS:
                rows.append([NONE] * 4)
                continue
            i = keys.index(key)
            film = films[i]
            code = REMOTE[i] if REMOTE[i] is not None else NONE
            rows.append([film['value'], C1_FIRST + i if remote else NONE, film['value'], code])
        out['conversions'].append(dict(stock=name, props=list(props), rows=rows + [[END] * 4]))
    entries = {}
    for i in range(1024):
        prop, kind, _, record = struct.unpack_from('<HBBI', t20.ram, sym['setp_avail_list'] + 8 * i)
        if prop == END:
            break
        entries[prop] = (i, kind, record)
    for name, prop in codes['avail']:
        index, kind, record = entries[prop]
        if kind != 0 or record != sym[name]:
            raise ValueError(f'availability entry for {prop:#x} is not {name}')
        rows, size = [], codes['avail_row']
        while (value := i32(record + size * len(rows))[0]) != NONE:
            rows.append(t20.ram[record + size * len(rows):record + size * len(rows) + size])
        terminator = t20.ram[record + size * len(rows):record + size * len(rows) + size]
        flags = next(r for r in rows if i32_of(r) == CLASSIC_CHROME)[4:]
        rows += [struct.pack('<i', f['value']) + flags for f in films]
        entry = dict(stock=name, prop=prop, index=index, rows=[r.hex() for r in rows + [terminator]])
        if size != 28:
            entry['row'] = size
        out['avail'].append(entry)
    for stem, headers, children in PICKERS:
        lists = {tuple(u32(sym[h] + ROWS_OFFSET, 2)) for h in headers}
        if lists != {(sym[stem + '_rows'], sym[stem + '_resources'])}:
            raise ValueError(f'{headers} do not use {stem}_rows/_resources')
        rows, resources = [], []
        while (row := u32(sym[stem + '_rows'] + 8 * len(rows), 2))[0] != NONE:
            if row[1] and sym.get(children.get(row[0])) != row[1]:
                raise ValueError(f'{stem} key {row[0]} child {row[1]:#x} is not a named symbol')
            rows.append([row[0], children[row[0]] if row[1] else 0])
            resources.append(u32(sym[stem + '_resources'] + 48 * (len(rows) - 1), 12))
        at = next(i for i, r in enumerate(rows) if r[0] == INSERT_AFTER) + 1
        title = resources[at - 1][0]
        slugs = [f['slug'] for f in films]
        order = [slugs.index(slug) for slug in PICKER_ORDER_BY_TARGET.get(firmware_id, slugs) if slug in slugs]
        order += [i for i in range(len(films)) if i not in order]
        added_rows = [[keys[i], 0] for i in order]
        added_res = []
        provia = resources[next(j for j, r in enumerate(rows) if r[0] == 0)]
        donor_of = lambda film: resources[next(j for j, r in enumerate(rows) if r[0] == film['icon_key'])] \
            if 'icon_key' in film else provia
        for i, film in [(i, films[i]) for i in order]:
            words = [title] + [0] * 11
            for index, role in ROLES[stem].items():
                slug = film['slug'].replace('-', '_')
                if role in ICON_SIZES and film['slug'] not in X100VI_ORDER and firmware_id in OWN_ICON_TARGETS:
                    # Its own record (lib/films/icon-packs xpp/icons_x100f.c): STOCK art cut on the camera
                    # (Neutral's identity line, LEICA X's L + X), and the FILM ICONS packs answer it.
                    words[index] = f'XPP_ICON_WORD(film_icon_{slug}_{role})'
                    continue
                if role in ICON_SIZES and film['slug'] not in X100VI_ORDER:
                    # No X100VI artwork: Neutral shows PROVIA's stock icon, LEICA X Classic Chrome's.
                    donor = resources[next(j for j, r in enumerate(rows) if r[0] == film['icon_key'])] \
                        if 'icon_key' in film else provia
                    words[index] = donor[index]
                    continue
                words[index] = (added_icon_word(firmware_id, slug, role) if role in ICON_SIZES
                                else f'XPP_MENU_TEXT_WORD(film_sims_{role}_{slug})')
            if stem == 'quickmenu_fsim' and firmware_id in VALUE_ICON_TARGETS:
                # The X100F's Q rows carry their 80x48 icon in word 0 (stock rows 0xff0004d4..e2, word 4 is 0): the Q
                # tile and the Q film list draw it, so an added film's word 0 is its own Q icon, not the row
                # before's (PRO Neg. Std.'s, which the tile showed for every added film up to camera test R).
                words[0] = words[4]
            if stem == 'recmenu_fsim':
                # Word 1 is the I.Q. list's row value (stock: a 150x42 strip icon, 0xff00058a..8f). On
                # VALUE_ICON_TARGETS every added film draws its own strip icon, as stock's films do.
                if firmware_id in VALUE_ICON_TARGETS:
                    words[1] = (added_icon_word(firmware_id, slug, 'value') if film['slug'] in X100VI_ORDER
                                else f'XPP_ICON_WORD(film_icon_{slug}_value)')
                else:
                    words[1] = f'XPP_ICON_WORD(film_sims_{slug}_q_icon)' if film['slug'] in X100VI_ORDER else donor_of(film)[1]
            added_res.append(words)
        out['pickers'].append(dict(stem=stem, headers=headers, stock_rows=len(rows),
                                   rows=rows[:at] + added_rows + rows[at:],
                                   resources=resources[:at] + added_res + resources[at:]))
    return out


def i32_of(row):
    return struct.unpack_from('<i', row)[0]


def target_header_arrays(firmware_id):
    """The array names a target header declares extern (decomp/mods/targets/<id>.h), or none."""
    path = ROOT / 'decomp/mods/targets' / f'{firmware_id}.h'
    if not path.exists():
        return set()
    text = re.sub(r'/\*.*?\*/', '', path.read_text(), flags=re.S)
    names = set()
    for statement in re.findall(r'\bextern\b[^;]*;', text):
        names.update(re.findall(r'\b([A-Za-z_]\w*)\s*\[\s*\]', statement))
    return names


def render_menu(menu, descriptions, firmware_id='xt20-211'):
    word = lambda v: v if isinstance(v, str) else f'{v:#x}' if v > 9 or v < 0 else str(v)
    body = 'X-T20 2.11' if firmware_id == 'xt20-211' else firmware_id
    films, keys = menu['films'], menu['keys']
    pairs = ', '.join(str(k) for k in keys) + ' = stored ' + ', '.join(str(f['value']) for f in films)
    lines = [f'/* Generated by generate.py from the registered {body} firmware. Do not edit.',
             f' * Stock selection tables with the added films (keys {pairs}), and the',
             ' * card words that point the stock headers at them. */']
    if firmware_id == 'xt20-211':
        # Another target's header names its own generated file (film_menu.<target>.generated.c).
        lines += ['#ifdef XPP_FILM_MENU_SOURCE', '#include XPP_FILM_MENU_SOURCE', '#else']
    includes = ['#include "x70mod.h"', '#include "xpp_icons.h"', '#include "xpp_menu_entries.h"']
    if firmware_id in MENU_HEADER_TARGETS:
        # The target's menu_layout generates its table header offsets (lib/menu/xpp-layout).
        includes.append('#include "xpp_menu_header.h"')
    if firmware_id == 'x100f-212':
        includes.append('#include "film_xt20_icons.h"')
    lines += includes + ['']
    gated = firmware_id != 'xt20-211'
    if gated:
        # Another target's file honours the target header's film allow-list (bit i: MENU_FILMS[i];
        # default every film), so a build can offer fewer films with fewer table rows.
        lines += ['#ifndef XPP_FILM_SIMS_ALLOW', '#define XPP_FILM_SIMS_ALLOW 0xffffffffu', '#endif',
                  '#define FILM_SIMS_ALLOWED(i) ((XPP_FILM_SIMS_ALLOW >> (i)) & 1u)', '']
    def guard(i, body, otherwise=None):
        if not gated or i is None:
            return body
        return [f'#if FILM_SIMS_ALLOWED({i})', *body, *(['#else', *otherwise] if otherwise else []), '#endif']
    film_of_key = {k: i for i, k in enumerate(keys)}
    for index, (film, description) in enumerate(zip(films, descriptions)):
        film_lines = []
        slug = film['slug'].replace('-', '_')
        film_lines.append(f'XPP_MENU_TEXT(film_sims_name_{slug}, {json.dumps(film["label"])});')
        # The X100VI's own lines: lib/menu/xpp draws a '\n' text one line at a time, and a
        # line wider than the description box draws nothing.
        film_lines.append(f'XPP_MENU_TEXT(film_sims_description_{slug}, {json.dumps(description)});')
        sizes = {**ICON_SIZES, 'value': VALUE_SIZE} if firmware_id in VALUE_ICON_TARGETS else ICON_SIZES
        if firmware_id in OWN_ICON_TARGETS and film['slug'] not in X100VI_ORDER:
            film_lines += [f'XPP_ICON_EXTERN(film_icon_{slug}_{style});' for style in sizes]
        for style, (width, height) in sizes.items() if film['slug'] in X100VI_ORDER and firmware_id != 'x100f-212' else ():
            film_lines.append(f'extern const unsigned char film_sims_{slug}_{style}_gvff[];')
            film_lines.append(f'XPP_ICON(film_sims_{slug}_{style}_icon, {width}, {height}, film_sims_{slug}_{style}_gvff);')
        lines += guard(index, film_lines)
    lines.append('')
    externs = sorted({c['stock'] for c in menu['conversions']} | {a['stock'] for a in menu['avail']}
                     | {h for p in menu['pickers'] for h in p['headers']}
                     | {p['stem'] + s for p in menu['pickers'] for s in ('_rows', '_resources')}
                     | {r[1] for p in menu['pickers'] for r in p['rows'] if r[1]})
    # Stock arrays the target header already declares (as writable char arrays: lib/menu rewrites
    # their rows) are not declared again; this file only takes their addresses.
    externs = [name for name in externs if name not in target_header_arrays(firmware_id)]
    lines.append('extern const char setp_conv_tables[], setp_avail_list[];')
    lines += [f'extern const char {name}[];' for name in externs]
    lines.append('')
    # Global, not static: stock code reads these tables, so the audit's stock_reads pairs name them
    # (mod.json) and need their linked ranges.
    for c in menu['conversions']:
        name = c['stock'].replace('film_', 'film_sims_')
        lines.append(f"const int {name}[{'' if gated else len(c['rows'])}][4] = {{")
        tail = []
        for key, r in enumerate(c['rows']):
            row = f"    {{ {', '.join(word(v) for v in r)} }},"
            none = f"    {{ {', '.join(word(NONE) for _ in r)} }},"
            entry = guard(film_of_key.get(key), [row], [none])
            # Keys from 22 (the sentinels, then films 2..) exist only when one of those films is allowed,
            # so a build offering films 0 and 1 only has camera test H's 23 rows.
            if gated and KEY_FIRST + 2 <= key < len(c['rows']) - 1:
                tail += entry
                continue
            if tail and key == len(c['rows']) - 1:
                lines += ['#if (XPP_FILM_SIMS_ALLOW >> 2) != 0', *tail, '#endif']
            lines += entry
        lines.append('};')
        lines += [f"FM_HOOK_WORD((unsigned int)setp_conv_tables + 4 * {p:#x}, {name}, {c['stock']}, FM_PHASE_STARTUP);"
                  for p in c['props']]
        lines.append('')
    for a in menu['avail']:
        name = a['stock'].replace('film_', 'film_sims_')
        lines.append(f"const unsigned char {name}[{'' if gated else len(a['rows'])}][{a.get('row', 28)}] = {{")
        first_film = len(a['rows']) - 1 - len(films)      # the films' rows, then the terminator
        for n, r in enumerate(a['rows']):
            i = n - first_film if 0 <= n - first_film < len(films) else None
            lines += guard(i, ['    { ' + ', '.join(f'{b:#04x}' for b in bytes.fromhex(r)) + ' },'])
        lines.append('};')
        lines.append(f"FM_HOOK_WORD((unsigned int)setp_avail_list + 8 * {a['index']} + 4, {name}, {a['stock']}, FM_PHASE_STARTUP);")
        lines.append('')
    for p in menu['pickers']:
        stem = 'film_sims_' + p['stem']
        lines.append(f"const unsigned int {stem}_rows[{'' if gated else len(p['rows']) + 1}][2] = {{")
        for r in p['rows']:
            lines += guard(film_of_key.get(r[0]), [f"    {{ {word(r[0])}, {'(unsigned int)' + r[1] if r[1] else '0'} }},"])
        lines.append('    { 0x7ffffffe, 0 },')
        lines.append('};')
        lines.append(f"const unsigned int {stem}_resources[{'' if gated else len(p['resources'])}][12] = {{")
        for r, res in zip(p['rows'], p['resources']):
            lines += guard(film_of_key.get(r[0]), ['    { ' + ', '.join(word(v) for v in res) + ' },'])
        lines.append('};')
        for h in p['headers']:
            rows_off = 'XPP_MENU_ROWS_OFFSET' if firmware_id in MENU_HEADER_TARGETS else f'{ROWS_OFFSET:#x}'
            res_off = 'XPP_MENU_RESOURCES_OFFSET' if firmware_id in MENU_HEADER_TARGETS else f'{RESOURCES_OFFSET:#x}'
            lines.append(f"FM_HOOK_WORD((unsigned int){h} + {rows_off}, {stem}_rows, {p['stem']}_rows, FM_PHASE_STARTUP);")
            lines.append(f"FM_HOOK_WORD((unsigned int){h} + {res_off}, {stem}_resources, {p['stem']}_resources, FM_PHASE_STARTUP);")
        lines.append('')
    if firmware_id == 'xt20-211':
        lines.append('#endif')
    return add_card_rows('\n'.join(lines), firmware_id)


# CARD FILMS on the X100F (card-films, cards.c; x100f-212.h XPP_FILM_CARDS): card film k is stored film value
# CARD_STORED + k, menu key CARD_KEY + k (after LEICA X's 28), conversion row {CARD_STORED + k, CARD_C1 + k,
# CARD_STORED + k, CARD_REMOTE + k} (c3 is this body's own recipe code: there is no Fujifilm remote code), with
# Classic Chrome's availability flags as the added films, and a row after Neutral in every list: the I.Q., Fn and
# custom-setting pickers name it by cards.c's text records and draw its icon slots, the Q list draws its Q slot, the
# bracket lists name it. Each row is `#if XPP_FILM_CARDS > k`, so XPP_FILM_CARDS 0 keeps the tables of camera test P byte for
# byte. Applied to the rendered text (render_menu), and by --cards-committed to the committed file (no DAT needed).
CARD_SLOTS_BY_TARGET = {'x100f-212': 6}
CARD_STORED, CARD_KEY, CARD_C1, CARD_REMOTE = 25, 29, 22, 0x40
CARD_MARK = '/* CARD FILMS (generate.py add_card_rows) */'


def add_card_rows(text, firmware_id):
    slots = CARD_SLOTS_BY_TARGET.get(firmware_id, 0)
    if not slots or CARD_MARK in text:
        return text
    lines = text.split('\n')
    out = []
    guard = lambda k, body: [f'#if XPP_FILM_CARDS > {k}', *body, '#endif']
    hex_ = lambda v: f'{v:#x}' if v > 9 else str(v)
    i = 0
    table = None
    while i < len(lines):
        line = lines[i]
        out.append(line)
        if line.startswith('#define FILM_SIMS_ALLOWED('):
            out += ['', CARD_MARK, '#ifndef XPP_FILM_CARDS', '#define XPP_FILM_CARDS 0', '#endif',
                    'extern struct xpp_menu_text film_card_names[], film_card_details[];']
            for k in range(slots):
                out += guard(k, [f'XPP_ICON_EXTERN(film_card_{k}_picker);', f'XPP_ICON_EXTERN(film_card_{k}_q);']
                             + ([f'XPP_ICON_EXTERN(film_card_{k}_value);'] if firmware_id in VALUE_ICON_TARGETS else []))
        if line.startswith('const int film_sims_conv_table'):
            table = 'film'
        elif line.startswith('const int film_sims_bracket_conv_table'):
            table = 'bracket'
        elif line.startswith('const unsigned char film_sims_') and 'avail_record' in line:
            table = 'avail'
        elif line.startswith('const unsigned int film_sims_') and line.split('[')[0].endswith('_rows'):
            table = 'rows'
        elif line.startswith('const unsigned int film_sims_') and line.split('[')[0].endswith('_resources'):
            table = 'res'
        nxt = lines[i + 1] if i + 1 < len(lines) else ''
        if table in ('film', 'bracket') and nxt == '    { 0xffff, 0xffff, 0xffff, 0xffff },':
            for k in range(slots):
                v = hex_(CARD_STORED + k)
                c1 = hex_(CARD_C1 + k) if table == 'film' else '0x7ffffffe'
                out += guard(k, [f'    {{ {v}, {c1}, {v}, {hex_(CARD_REMOTE + k)} }},'])
            table = None
        if table == 'avail' and line.startswith('    { 0x18, '):
            leica = line
        if table == 'avail' and nxt.startswith('    { 0xfe, 0xff, 0xff, 0x7f'):
            for k in range(slots):
                out += guard(k, [leica.replace('{ 0x18, ', '{ ' + f'{CARD_STORED + k:#04x}' + ', ', 1)])
            table = None
        if table == 'rows' and line == '#endif' and lines[i - 1] == '    { 0x1b, 0 },':
            for k in range(slots):
                out += guard(k, [f'    {{ {hex_(CARD_KEY + k)}, 0 }},'])
        if table == 'res' and line == '#endif' and ('film_icon_neutral' in lines[i - 1] or
                                                     'film_sims_name_neutral' in lines[i - 1]):
            for k in range(slots):
                # Word 1 (the I.Q. row value, VALUE_ICON_TARGETS) draws the card's own strip slot, not Neutral's.
                row = (lines[i - 1].replace('XPP_ICON_WORD(film_icon_neutral_value)', f'XPP_ICON_WORD(film_card_{k}_value)')
                       .replace('XPP_MENU_TEXT_WORD(film_sims_name_neutral)', f'XPP_MENU_TEXT_WORD(film_card_names[{k}])')
                       .replace('XPP_MENU_TEXT_WORD(film_sims_description_neutral)', f'XPP_MENU_TEXT_WORD(film_card_details[{k}])')
                       .replace('XPP_ICON_WORD(film_icon_neutral_picker)', f'XPP_ICON_WORD(film_card_{k}_picker)')
                       .replace('XPP_ICON_WORD(film_icon_neutral_q)', f'XPP_ICON_WORD(film_card_{k}_q)'))
                out += guard(k, [row])
        i += 1
    return '\n'.join(out)


def render_sources(receipt, *, stock_slugs, header, body_path, stored=None, last_slugs=(), icon_only=(),
                   stock_groups=None):
    """film_icon_names and film_sources for card films (lib/films/<body>/include/<header>):
    the X70's slugs; stock films marked as not given except the groups stock_groups has for
    a slug, the added films their recipes. `stored`: the stored film value per stock slug, for a
    body whose conversion reads it beside the mark. `last_slugs`: stock slugs after the added films."""
    nums = lambda values: ', '.join(str(v) for v in values)
    def marked(slug):
        """A stock film's groups, not given; `stored` puts the film's stored value beside the mark."""
        mark = lambda count: [STOCK_MARK, stored[slug] if stored else STOCK_MARK] + [STOCK_MARK] * (count - 2)
        return dict(matrix=mark(9), chroma=mark(4), bounds=[0] * 4, corrections=mark(5), gains=mark(5), points=mark(28))
    given = ([f' * not given ({STOCK_MARK:#x}, then the stored film value), so a card film keeps that film\'s stock',
              ' * processing for what it leaves out; the added films give their recipes, on the standard segments. */']
             if stored else
             [f' * not given ({STOCK_MARK:#x}), so a card film keeps the stock processing for what it',
              ' * leaves out; the added films give their recipes, on the standard segments. */'])
    lines = [f'/* Generated by lib/films/picker/xpp/generate.py. Do not edit. Card films ({body_path}/',
             f' * include/{header}): every slug the X70 accepts; stock films mark each group as',
             *given,
             '#include "film_sims.h"', '',
             'const struct film_icon_name film_icon_names[FILM_ICON_NAMES] = {']
    slugs = [*stock_slugs, *(r['slug'] for r in receipt['films']), *last_slugs]
    # icon_only: slugs a card file may name as `icon` that are no `base` (film_sources has no entry for them).
    lines += [f'    {{ "{slug}", 0, 0 }},' for slug in [*slugs, *icon_only]]
    lines += ['};', '']
    # The card-film artwork lib/film-storage's parser gives a film without a known `icon`
    # (lib/films/generate.py writes the X70's; this body has none, FILM_CUSTOM_ICON_* are 0).
    lines += ['const unsigned int film_custom_icons[2] = {FILM_CUSTOM_ICON_PICKER, FILM_CUSTOM_ICON_Q};', '',
              'const struct film_recipe film_sources[FILM_SOURCE_COUNT] = {']
    stock = lambda slugs: [(slug, dict(marked(slug), **(stock_groups or {}).get(slug, {}))) for slug in slugs]
    for slug, r in stock(stock_slugs) + [(r['slug'], r) for r in receipt['films']] + stock(last_slugs):
        lines.append(f'    /* {slug} */')
        lines.append(f"    {{ {{ {nums(r['matrix'])} }}, {{ {nums(r['chroma'])} }}, {{ {nums(r['bounds'])} }},")
        lines.append(f"      {{ {nums(r['corrections'])} }}, {{ {nums(r['gains'])} }}, {{ {nums(STANDARD)} }}, 0,")
        lines.append(f"      {{ {nums(r['points'])} }} }},")
    lines += ['};', f'typedef char film_sources_count[FILM_ICON_NAMES == {len(slugs) + len(icon_only)}'
              + (f' && FILM_SOURCE_COUNT == {len(slugs)}' if icon_only else '') + ' ? 1 : -1];', '']
    return '\n'.join(lines)


def render_xt20_sources(receipt):
    """lib/films/xt20-choice/include/film_cards_body_xt20.h takes the slot of a stock base from the mark."""
    return render_sources(receipt, stock_slugs=STOCK_SLUGS, header='film_gen_xt20.h', body_path='lib/films/xt20',
                          stored=STORED, last_slugs=ACROS_SLUGS)


def standard_sources(body, receipt):
    """The receipt with each film's tone curve refit from the body's segments onto the standard ones, the
    form a card film's own curve has (film_sources holds struct film_recipe, 28 points on STANDARD)."""
    films = []
    for film in receipt['films']:
        points, _ = fit_standard(lambda x, film=film: evaluate(body.segments, film['points'], x), STANDARD)
        films.append(dict(film, points=points))
    return dict(receipt, films=films)


# Card files are authored on the X70 (film_sources of lib/films/generate.py, chroma in recipe order
# CrCr, CrCb, CbCr, CbCb). A file's matrix or chroma is the X70's rendering of its base times a
# change, so on the X-T3 it is file * inverse(X70 base) * X-T3 base. The factor behind the file's
# value is nearly the same for every base: it is the step between the two bodies' inputs.
CARD_BASE_SHIFT = 14             # XT3_CARD_BASE_SHIFT (film_gen_xt3.h), XT4_CARD_BASE_SHIFT (film_gen_xt4.h)
# The bodies' ids of the stock films with data, and the base whose entry the others use: their stored
# film is PROVIA, and the X70's monochrome and sepia films have no chroma to relate a file to. Positive Film,
# which the X70 does not have, uses it too.
XT3_STOCK_SLUGS = {0: 'provia', 3: 'velvia', 1: 'astia', 13: 'classic-chrome', 12: 'pro-neg-hi', 11: 'pro-neg-std',
                   18: 'eterna'}
XT4_STOCK_SLUGS = {**XT3_STOCK_SLUGS, 19: 'classic-neg', 20: 'bleach-bypass'}
UNMAPPED_BASE = 'provia'


def x70_film_sources():
    """{slug: {matrix, chroma, ...}}: the X70 1.10's own version of every film a card file may start from."""
    from decomp.mods.lib.films import generate as x70
    with tempfile.TemporaryDirectory() as out:
        x70.generate(Path(out), 'x70-110')
        receipt = json.loads((Path(out) / 'film-provenance.json').read_text())
    return {source['slug']: source for source in receipt['sources']}


def base_factor(source, target, size):
    """inverse(source) * target for size x size matrices in row order, Q(CARD_BASE_SHIFT)."""
    rows = [[Fraction(v) for v in source[size * i:size * i + size]] +
            [Fraction(v) for v in target[size * i:size * i + size]] for i in range(size)]
    for i in range(size):
        pivot = next(k for k in range(i, size) if rows[k][i])
        rows[i], rows[pivot] = rows[pivot], rows[i]
        rows[i] = [v / rows[i][i] for v in rows[i]]
        for k in range(size):
            if k != i:
                rows[k] = [a - rows[k][i] * b for a, b in zip(rows[k], rows[i])]
    factor = [round(v * (1 << CARD_BASE_SHIFT)) for row in rows for v in row[size:]]
    if any(not -0x8000 <= v <= 0x7fff for v in factor):
        raise ValueError('a card base factor does not fit 16 bits')
    return factor


def card_bases(receipt, slugs, stock_slugs, columns):
    """Per slug of film_sources: the `columns` (stored film, slot) a card film on that base runs on and its two factors."""
    x70 = x70_film_sources()
    body = {stock_slugs[s['stored']]: s for s in receipt['stock']}
    body.update({f['slug']: dict(f, stored=0, slot=0) for f in receipt['films']})
    bases = []
    for slug in slugs:
        base = slug if slug in body and slug in x70 else UNMAPPED_BASE
        d0, d1, o0, o1 = body[base]['chroma']
        bases.append(dict(slug=slug, base=base, **{c: body[base][c] for c in columns},
                          matrix=base_factor(x70[base]['matrix'], body[base]['matrix'], 3),
                          chroma=base_factor(x70[base]['chroma'], [d0, o0, o1, d1], 2)))
    return bases


def render_bases(body, bases, columns):
    """<body>_card_bases (film_gen_<body>.h struct <body>_card_base): the factors, then the entry's `columns`."""
    nums = lambda values: ', '.join(str(v) for v in values)
    lines = ['', f'/* film_sources order: what carries a card film on each base to this body (film_gen_{body.slug}.h). A base',
             f' * this body has no film data for (monochrome, sepia) has {UNMAPPED_BASE}\'s entry. The luma bands',
             ' * above are this body\'s own also for the stock films: a file that gives part of them keeps the rest. */',
             f'const struct {body.slug}_card_base {body.slug}_card_bases[FILM_SOURCE_COUNT] = {{']
    lines += [f"    {{ {{ {nums(b['matrix'])} }}, {{ {nums(b['chroma'])} }}, {nums(b[c] for c in columns)} }},   /* {b['slug']} */"
              for b in bases]
    return '\n'.join([*lines, '};', ''])


def card_sources(body, receipt, stock_slugs, extra, columns):
    """The card-film sources of a body with channel31 curves, whose receipt['stock'] gives its own stock films by
    stored value (`stock_slugs` names them) with their luma bands: `extra` are the slugs past the X70's stock
    films it ships itself. Adds the bases to the receipt."""
    slugs = [*STOCK_SLUGS, *extra]
    bases = receipt['card_bases'] = card_bases(receipt, slugs + [f['slug'] for f in receipt['films']], stock_slugs,
                                                columns)
    luma = {stock_slugs[s['stored']]: s['luma_bands'] for s in receipt['stock']}
    return render_sources(standard_sources(body, receipt), stock_slugs=slugs, header=f'film_gen_{body.slug}.h',
                          body_path=f'lib/films/{body.slug}', icon_only=['leica-x'],
                          stock_groups={b['slug']: luma[b['base']] for b in bases if b['base'] in luma}) + \
        render_bases(body, bases, columns)


def render_labels(body, descriptions):
    """lib/films' rows of the body: one label per film, recipe order, then one per card-film
    slot, whose text lib/films' xpp/cards.c writes when it publishes. On a body with film
    artwork (body.icons) each film row's icon, tile and badge words are its film's artwork
    (FILM_<BODY>_ARTWORK of film_<body>_artwork.h); the card rows keep the like row's artwork."""
    prefix, upper = f'film_{body.slug}', body.slug.upper()
    lines = ['/* Generated by lib/films/picker/xpp/generate.py from the registered X100VI 1.31 firmware\'s',
             ' * descriptions. Do not edit. */', '#include "xpp_menu_stock.h"', f'#include "film_{body.slug}.h"']
    if body.icons:
        lines.append(f'#include "{prefix}_artwork.h"')
    lines += ['',
             f'extern struct xpp_menu_text film_card_names[{upper}_FILM_CARDS], film_card_details[{upper}_FILM_CARDS];',
             f'typedef char film_card_slots[{upper}_FILM_CARDS == {CARD_SLOTS} ? 1 : -1];', '']
    def artwork(slug):
        return f'{prefix.upper()}_ARTWORK({slug})' if body.icons else '0, 0, 0'
    for film, description in zip(body.films, descriptions):
        slug = film['slug'].replace('-', '_')
        label = film_label(film, body.slug)
        if body.slug == 'xt20':
            description = XT20_DESCRIPTIONS.get(film['slug'], description)
        lines.append(f'XPP_MENU_TEXT({prefix}_name_{slug}, {json.dumps(label)});')
        lines.append(f'XPP_MENU_TEXT({prefix}_description_{slug}, {json.dumps(description)});')
    lines += ['', f'const struct xpp_menu_stock_label film_labels[{len(body.films) + CARD_SLOTS}] = {{']
    for film in body.films:
        slug = film['slug'].replace('-', '_')
        lines.append(f'    {{ &{prefix}_name_{slug}, &{prefix}_description_{slug}, {artwork(slug)} }},')
    for slot in range(CARD_SLOTS):
        lines.append(f'    {{ &film_card_names[{slot}], &film_card_details[{slot}], 0, 0, 0 }},')
    lines += ['};', '']
    return '\n'.join(lines)


def film_descriptions(body, texts):
    return ['Linear tone and\nidentity color' if film.get('tone') == 'linear'
            else film.get('description') or texts[film['slug']] for film in body.films]


def outputs_xt20(body):
    receipt = generate(body)
    menu = menu_data(Firmware('xt20-211', body.store))
    icons, texts = x100vi_ui()
    descriptions = film_descriptions(body, texts)
    write_assets(icons)
    receipt['menu'] = dict(keys=KEYS,
                           labels=[f['label'] for f in MENU_FILMS], descriptions=descriptions,
                           pickers={p['stem']: [r[0] for r in p['rows']] for p in menu['pickers']},
                           availability={a['stock']: a['index'] for a in menu['avail']})
    return {body.c_out: render_c(receipt, body), MENU_OUT: render_menu(menu, descriptions),
            body.json_out: json.dumps(receipt, indent=1) + '\n',
            body.labels_out: render_labels(body, descriptions), SOURCES_OUT: render_xt20_sources(receipt)}


def xt3_menu_binding():
    """The X-T3's FILM SIMULATION lists, read from the stock image and checked against the
    hand-authored facts (lib/menu-stock-choices/film-xt3/menu_tables.json): per list the
    stock rows (key, child symbol) every header of the list shares."""
    facts = json.loads(XT3_MENU_FACTS.read_text())
    target = json.loads(XT3_TARGET.read_text())
    if facts['firmware'] != target['firmware'] or target['firmware'] != 'xt3-511':
        raise ValueError('menu_tables.json names another firmware than the X-T3 target')
    sym = {k: int(v, 16) for k, v in target['symbols'].items()}
    layout = target['menu_layout']
    field = {f['name']: int(f['offset']) for f in layout['table_header']['fields']}
    row_end, array = int(layout['row_end'], 16), int(layout['table_array'], 16)
    read = curve_registry.firmware_reader('xt3-511')

    def word(address):
        return struct.unpack('<I', read(address, 4))[0]

    def header(symbol, expected_property):
        at = sym[symbol]
        ident = word(at + field['id'])
        if word(array + 4 * ident) != at:
            raise ValueError(f'{symbol}: id {ident:#x} is not its index in the table array')
        if expected_property is not None and struct.unpack('<H', read(at + field['property'], 2))[0] != expected_property:
            raise ValueError(f'{symbol}: property differs from {expected_property:#x}')
        return at

    return stock_menu_binding(facts, sym, read, field, row_end, header)


def xt4_menu_binding():
    """The X-T4's FILM SIMULATION lists, read from the stock image and checked against the
    hand-authored facts (lib/menu-stock-choices/film-xt4/menu_tables.json). The tables are the
    sibling rows of firmware/xt4/2.12/facts.json (xp4_menu_tables), whose 0x20-byte header layout,
    8-byte rows and end key that locator checked on this image; the header's id indexes the table
    array it found by votes, so only the property, rows and resources are checked here."""
    return located_menu_binding('xt4-212', XT4_MENU_FACTS, XT4_FACTS)


def located_menu_binding(firmware_id, menu_facts, body_facts):
    """A body's FILM SIMULATION lists by xt4_menu_binding's procedure: its menu_tables.json facts
    checked against the xp4_menu_tables rows of its facts.json on its own image."""
    from tools.bringup.locators import xp4_menu_tables as tables
    facts = json.loads(menu_facts.read_text())
    located = json.loads(body_facts.read_text())
    if facts['firmware'] != located['firmware_id'] or located['firmware_id'] != firmware_id:
        raise ValueError(f'menu_tables.json names another firmware than the {firmware_id} facts')
    sym = {name: row['address'] for name, row in
           located['facts'].get('mod_symbols', {'value': {'symbols': {}}})['value']['symbols'].items()}
    # A generated target's own declared symbols join the located ones, as they do at link time.
    target = ROOT / 'decomp/mods/targets' / f'{firmware_id}.json'
    if target.is_file():
        sym.update((name, int(value, 16)) for name, value in json.loads(target.read_text()).get('symbols', {}).items())
    # Field offsets of the locator's header struct (one format character per field, no padding).
    sizes = [struct.calcsize('<' + code) for code in tables.HEADER.format.lstrip('<')]
    field = dict(zip(tables.FIELD_NAMES, (sum(sizes[:n]) for n in range(len(sizes)))))
    read = curve_registry.firmware_reader(firmware_id)

    def header(symbol, expected_property):
        at = sym[symbol]
        values = dict(zip(tables.FIELD_NAMES, tables.HEADER.unpack(read(at, tables.NODE_BYTES))))
        if expected_property is not None and values['property'] != expected_property:
            raise ValueError(f'{symbol}: property differs from {expected_property:#x}')
        return at

    return stock_menu_binding(facts, sym, read, field, tables.END_KEY, header)


def stock_menu_binding(facts, sym, read, field, row_end, header):
    """Per list of a body's menu_tables.json facts: the stock rows (key, child symbol) every header
    of the list shares. `header(symbol, property)` checks one table header and returns its address."""
    prop = int(facts['property'], 16)

    def word(address):
        return struct.unpack('<I', read(address, 4))[0]

    lists = []
    for name, spec in facts['lists'].items():
        stem = spec['stem']
        rows_at, records_at = sym[stem + '_rows'], sym[stem + '_resources']
        for symbol in spec['headers']:
            at = header(symbol, prop)
            if (word(at + field['rows']), word(at + field['resources'])) != (rows_at, records_at):
                raise ValueError(f'{symbol} does not use {stem}_rows/_resources')
        children = {int(k, 16): v['table'] for k, v in spec['children'].items()}
        rows = []
        while (key := word(rows_at + 8 * len(rows))) != row_end:
            child = word(rows_at + 8 * len(rows) + 4)
            if bool(child) != (key in children) or (child and child != sym[children[key]]):
                raise ValueError(f'{stem} key {key:#x}: child {child:#x} is not the fact {children.get(key)}')
            rows.append((key, children.get(key)))
        for child in spec['children'].values():
            header(child['table'], int(child['property'], 16))
        lists.append(dict(name=name, stem=stem, headers=spec['headers'], rows=rows,
                          children=[c for _, c in rows if c], words=spec['words']))
    return dict(property=prop, extra=facts['extra_rows'], lists=lists)


def render_stock_menu(binding, firmware, facts):
    """film.c of the X-T20 for another body's lists (`firmware` names the registered firmware, `facts`
    its menu_tables.json): the stock rows restated, the binding, and SD card words that repoint each
    header's rows and records at the copies. Records are copied from stock at run time
    (lib/menu-stock-choices)."""
    lists = binding['lists']
    spec = json.loads(facts.read_text())
    title = spec.get('title', f"FILM SIMULATION (UI_SETP_FILM_SIM {binding['property']:#x})")
    lines = [f'/* Generated by lib/films/picker/xpp/generate.py from the registered {firmware} firmware and',
             f' * {facts.relative_to(ROOT / "decomp/mods").as_posix()}. Do not edit.',
             f" * {title} as a stock option list for lib/menu-stock-choices:",
             ' * the stock rows of the I.Q. picker (and its alternate header), the Fn chooser and the Q',
             ' * list restated, children included, with room for the extra rows. The library compares',
             ' * them with the stock arrays before it adds a row. */',
             '#include "x70mod.h"', '#include "xpp_menu_stock.h"', '',
             f"#define EXTRA {binding['extra']}        /* extra rows per list: the added films and the card films */", '']
    externs = [f"{h}[]" for item in lists for h in item['headers']] + [f'{c}[]' for item in lists for c in item['children']]
    lines.append('extern char ' + ', '.join(sorted(set(externs))) + ';')
    lines.append('extern const struct xpp_stock_row ' + ', '.join(f"{i['stem']}_rows[]" for i in lists) + ';')
    lines.append('extern const struct xpp_stock_record ' + ', '.join(f"{i['stem']}_resources[]" for i in lists) + ';')
    lines.append('')
    lines.append('/* Global: an audit\'s stock_reads may name them (stock reads the copies). */')
    for item in lists:
        item['array'] = spec.get('array', 'xpp_stock_film') + '_' + item['name']
        item['count'] = len(item['rows'])
        rows = ', '.join('{ ' + hex(k) + ', ' + (f'(unsigned int){c}' if c else '0') + ' }' for k, c in item['rows'])
        lines.append(f"struct xpp_stock_row {item['array']}_rows[{item['count']} + EXTRA + 1] = {{")
        lines.append(f"    {rows}, {{ XPP_STOCK_ROW_END, 0 }} }};")
    for item in lists:
        lines.append(f"struct xpp_stock_record {item['array']}_records[{item['count']} + EXTRA];")
    lines.append('')
    for item in lists:
        headers = ', '.join(item['headers'] + ['0'])
        lines.append(f"static const char *const {item['name']}_headers[] = {{ {headers} }};")
    lines += ['', 'static const struct xpp_stock_list lists[] = {']
    for item in lists:
        w, stem = item['words'], item['stem']
        lines.append(f"    {{ {stem}_rows, {stem}_resources, {item['count']}, EXTRA,")
        lines.append(f"      {item['array']}_rows, {item['array']}_records, {item['name']}_headers,")
        lines.append(f"      .text_word = {w['text']}, .second_word = {w['second']}, .icon_word = {w['icon']}, "
                     f".tile_word = {w['tile']}, .badge_word = {w['badge']} }},")
    codec = json.loads(facts.read_text()).get('choice_codec')
    if codec not in (None, 'film'):
        raise ValueError(f'{facts.name} names an unknown choice_codec: {codec}')
    lines += ['};', '']
    if codec:       # card films are saved by file number, as film/film.c does
        lines += ['extern const char *FM_filmEncodeChoice(unsigned int key) __attribute__((weak));',
                  'extern unsigned int FM_filmDecodeStillChoice(const char *name) __attribute__((weak));',
                  f"XPP_STOCK_BINDING({spec.get('binding', 'film_simulation')}, {binding['property']:#x}, lists,",
                  '                  .encode_choice = FM_filmEncodeChoice, .decode_choice = FM_filmDecodeStillChoice);', '']
    else:
        lines += [f"XPP_STOCK_BINDING({spec.get('binding', 'film_simulation')}, {binding['property']:#x}, lists);", '']
    for item in lists:
        for header in item['headers']:
            for offset, new, old in (('ROWS', 'rows', 'rows'), ('RESOURCES', 'records', 'resources')):
                lines.append(f"FM_HOOK_WORD((unsigned int){header} + XPP_MENU_{offset}_OFFSET, "
                             f"{item['array']}_{new}, {item['stem']}_{old}, FM_PHASE_STARTUP);")
    return '\n'.join(lines) + '\n'


def outputs_xt3(body):
    receipt = generate(body)
    sources = card_sources(body, receipt, XT3_STOCK_SLUGS, ['eterna'], ['slot'])
    texts = x100vi_ui()[1]
    descriptions = film_descriptions(body, texts)
    return {body.c_out: render_c(receipt, body), body.json_out: json.dumps(receipt, indent=1) + '\n',
            body.labels_out: render_labels(body, descriptions),
            XT3_MENU_OUT: render_stock_menu(xt3_menu_binding(), 'X-T3 5.11', XT3_MENU_FACTS),
            XT3_SOURCES_OUT: sources}


def outputs_xt4(body):
    receipt = generate(body)
    texts = x100vi_ui()[1]
    descriptions = film_descriptions(body, texts)
    xs10_shares_xt4_films(body)
    xe4_shares_xt4_films(body)
    fw = Firmware('xt4-212', body.store)
    receipt['stock'] = [dict(xt4_stock_film(fw, stored), luma_bands=stock_luma(fw, XT4_TABLES, stored))
                        for stored in XT4_SHARED]
    sources = card_sources(body, receipt, XT4_STOCK_SLUGS, ['eterna', 'classic-neg', 'bleach-bypass'], ['stored', 'slot'])
    return {body.c_out: render_c(receipt, body), body.json_out: json.dumps(receipt, indent=1) + '\n',
            body.labels_out: render_labels(body, descriptions),
            XT4_MENU_OUT: render_stock_menu(xt4_menu_binding(), 'X-T4 2.12', XT4_MENU_FACTS),
            XS10_MENU_OUT: render_stock_menu(located_menu_binding('xs10-311', XS10_MENU_FACTS, XS10_FACTS),
                                             'X-S10 3.11', XS10_MENU_FACTS),
            XS10_MOVIE_OUT: render_stock_menu(located_menu_binding('xs10-311', XS10_MOVIE_FACTS, XS10_FACTS),
                                              'X-S10 3.11', XS10_MOVIE_FACTS),
            XE4_MENU_OUT: render_stock_menu(located_menu_binding('xe4-201', XE4_MENU_FACTS, XE4_FACTS),
                                            'X-E4 2.01', XE4_MENU_FACTS),
            XT4_SOURCES_OUT: sources}


def outputs_xt30ii(body):
    receipt = generate(body)
    descriptions = film_descriptions(body, x100vi_ui()[1])
    return {body.c_out: render_c(receipt, body), body.json_out: json.dumps(receipt, indent=1) + '\n',
            body.labels_out: render_labels(body, descriptions)}


OUTPUTS = {'xt20': outputs_xt20, 'xt3': outputs_xt3, 'xt4': outputs_xt4, 'xt30ii': outputs_xt30ii}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--body', choices=[*BODIES, 'all'], default='all')
    parser.add_argument('--assets', action='store_true', help='only write the ignored out/ icon files')
    parser.add_argument('--extend-committed', action='store_true', help='add LEICA X to the committed outputs')
    parser.add_argument('--calibrate-committed', action='store_true',
                        help='apply calibrated_films.json to the committed outputs (a checkout without the LFS DATs)')
    parser.add_argument('--menu-target', help='only write film_menu.<target>.generated.c for another '
                        'target, from the committed films.generated.json descriptions')
    parser.add_argument('--cards-committed', help='add the card-film rows (add_card_rows) to the committed '
                        'film_menu.<target>.generated.c (a checkout without the DATs)')
    args = parser.parse_args(argv)
    if args.cards_committed:
        path = X100F / f'film_menu.{args.cards_committed}.generated.c'
        text = add_card_rows(path.read_text(), args.cards_committed)
        if args.check:
            if path.read_text() != text:
                raise SystemExit('stale: ' + path.name)
            return 0
        path.write_text(text)
        return 0
    if args.menu_target:
        descriptions = json.loads(JSON_OUT.read_text())['menu']['descriptions']
        path = X100F / f'film_menu.{args.menu_target}.generated.c'
        menu = menu_data(Firmware(args.menu_target, BODIES['xt20'].store), args.menu_target)
        text = render_menu(menu, descriptions, args.menu_target)
        if args.check:
            if not path.exists() or path.read_text() != text:
                raise SystemExit('stale: ' + path.name)
            return 0
        path.write_text(text)
        return 0
    if args.calibrate_committed:
        # The committed receipt with calibrated_films.json applied, for a checkout without the X-T20, X-H1 and X100VI
        # DATs a full run needs; a full run applies the same overrides to its own mapped recipes (same bytes).
        # The labels and menu files do not depend on the recipes and are left as they are.
        body = BODIES['xt20']
        receipt = apply_calibration(json.loads(JSON_OUT.read_text()))
        outputs = {body.c_out: render_c(receipt, body), JSON_OUT: json.dumps(receipt, indent=1) + '\n',
                   SOURCES_OUT: render_xt20_sources(receipt)}
        for path, text in outputs.items():
            if args.check:
                if not path.exists() or path.read_text() != text:
                    raise SystemExit('stale: ' + path.name)
            else:
                path.write_text(text)
        return 0
    if args.extend_committed:
        # Appends LEICA X (no firmware input) to the committed receipt, for a checkout without the LFS DATs
        # that a full run needs; a full run produces the same bytes (checked wherever those DATs are).
        body = BODIES['xt20']
        receipt = json.loads(JSON_OUT.read_text())
        film = FILMS[-1]
        entry = dict(slug=film['slug'], name=film['name'], value=film['value'], source=film['source'],
                     **leica_recipe(film))
        if receipt['films'][-1]['slug'] != film['slug']:
            receipt['films'].append(entry)
            receipt['menu']['descriptions'].append(LEICA_DESCRIPTION)
        else:
            receipt['films'][-1] = entry
            receipt['menu']['descriptions'][-1] = LEICA_DESCRIPTION
        descriptions = receipt['menu']['descriptions']
        outputs = {body.c_out: render_c(receipt, body), JSON_OUT: json.dumps(receipt, indent=1) + '\n',
                   body.labels_out: render_labels(body, descriptions), SOURCES_OUT: render_xt20_sources(receipt)}
        for path, text in outputs.items():
            path.write_text(text)
        return 0
    if args.assets:
        write_assets(x100vi_ui()[0])
        return 0
    outputs = {}
    for name in BODIES if args.body == 'all' else [args.body]:
        outputs.update(OUTPUTS[name](BODIES[name]))
    if args.check:
        stale = [p.name for p, text in outputs.items() if not p.exists() or p.read_text() != text]
        if stale:
            raise SystemExit('stale: ' + ', '.join(stale))
        return 0
    for path, text in outputs.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

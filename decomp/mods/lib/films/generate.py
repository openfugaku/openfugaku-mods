#!/usr/bin/env python3
"""Build hash-pinned film parameters and native UI extensions; no camera I/O.

Read the supplied DATs/ELF, never a user settings capture. Generated arrays,
fits, decoded streams and provenance belong in ignored out/ directories.
"""
import bisect
import functools
import hashlib
import json
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[4]
from tools.extract_x100vi import SOURCE_SHA256
from tools.extract_x100vi_film_engine import recover, x100vi_source
from tools.film_sim_recipes import (Firmware, DEFAULT_ELF, FACTORY_CFG, curve as stock_curve, factory_cfg,
                                    locate_tables, recipe as stock_recipe)
from decomp.mods.lib.color_chrome.firmware_tables import firmware_tables
from decomp.mods.lib.films import cross_camera
from decomp.mods.lib.films import film_svg
from decomp.mods.lib.films import film_icon_packs as icon_packs
from decomp.mods.lib.films import film_icon_geometry as icon_geometry
from decomp.mods.lib.films import sensor_relation
from decomp.mods.lib.films import tone_calibration
from decomp.mods.lib.films import ui_assets
from decomp.mods.lib.films.gain_records import provia_neutral
from decomp.mods.lib.films.info_plates import INFO_PLATES
from decomp.mods.lib.native_ui import (NativeCatalogOwner, StockSite, contribute, pointer as native_pointer,
                                       instruction_site, data_site, source_index, word_hook, plan_allocations)
from decomp.tools import mod_film
from decomp.mods.lib.films.stock_inputs import (BRACKET_LAYOUTS, REFERENCE, availability_rows, bracket_slots,
                                                code_table, compatibility_table, conversion_rows, extended_conversion,
                                                native_conversion_rows, native_films, native_setting,
                                                record_words, reference_witness, run_generator, selected_stock,
                                                CONVERSION_LAYOUTS_PATH, StockInputError)

X100VI_NAMES = ['ETERNA', 'Classic Neg.', 'ETERNA BLEACH', 'Nostalgic Neg.', 'REALA ACE',
                'ACROS', 'ACROS + Ye FILTER', 'ACROS + R FILTER', 'ACROS + G FILTER']
# The X100VI UI enum each profile carries over.
X100VI_ENUMS = [18, 19, 20, 21, 22, 14, 16, 15, 17]
# Films whose still at COLOR SPACE sRGB develops with the sRGB recipe and no color-space pass: on a gray the X100VI's
# conversion is a luma curve the sRGB recipe's tone curve already holds. Skipping the pass loses nothing measurable for
# ACROS, + Ye and + G; ACROS + R is 0.06 worse, which is accepted.
STILL_SRGB_DIRECT = ('ACROS', 'ACROS + Ye FILTER', 'ACROS + R FILTER', 'ACROS + G FILTER')
NEUTRAL_NAME = 'Neutral'
NEUTRAL_SLUG = 'neutral'
GAIN_UNITY = 0xff
# gain_source GAIN_X100VI_ROW + n: PROVIA's neutral gain table times the n-th X100VI 1.31
# highlight/shadow row's response (film_hs_ratio).
GAIN_X100VI_ROW = 0xf0
# X100VI 1.31 highlight/shadow tables. Each is a table of u32 cfg keys.
HS_ROW_TABLE = 0x365c7c8       # [kind*20 + processing index] -> row; kind 0 is the plain still
# Gain stage mode byte per processing index (0x31391ac packs it as group byte 0): 2 color, 1 monochrome.
GAIN_MODE = 0x365e1e8
# COLOR's chroma levels, -4 ... +4: nine u32 cfg keys (read at 0x313a2d4).
COLOR_LEVELS = 0x365f858


def color_levels(image):
    """The X100VI 1.31's COLOR chroma levels, -4 ... +4 (level / 128 multiplies the film's 2 x 2)."""
    levels = [image.cfg_value(image.u32(COLOR_LEVELS + 4*i)) for i in range(9)]
    if levels[4] != 128 or levels != sorted(set(levels)) or not (0 < levels[0] and levels[-1] < 256):
        raise ValueError(f'X100VI COLOR levels {levels}: not increasing bytes around 128')
    return levels
# RGB -> YCbCr matrices (0x313f6b0): selector-indexed nine Q10 keys; selector 3 is BT.709 (stills select BT.601).
# film_hs_slot of a plain DR100 still (value158 0): the slot the host models score with.
HS_DR100_SLOT = 1
PROVIA_HS_ROW = 1              # PROVIA's row (processing index 0); this body's neutral table stands for it
HS_SELECTORS = 0x365c3e8       # [(row-1)*4 + band] -> selector A; B at +0x1f0
HS_RECORD_IDS = 0x365b600      # [(selector-1)*7 + slot] -> record id
HS_SPLIT = 0x365cf98           # [(row-1)*7 + slot] -> first highlight entry
HS_RECORDS, HS_RECORD_COUNT = 0x1c84130, 0x1c893a4   # u32 id, 40 u16 (512 = x1), stride 0x54
# Anchor selectors per row: band 0 A (code 16, H/S +4), band 1 A (+2), band 2 A (0), band 3 A (-2).
HS_ANCHOR_BANDS = {4: 0, 2: 1, 0: 2, -2: 3}
# D RANGE PRIORITY STRONG: band 3's B record (code 0, one step past -2/-2) at DR400 (this body's slot 3).
HS_STRONG_BAND, HS_DR400_SLOT = 3, 3
# Processing indices whose rows carry this body's stock tones past +2 (tone-steps): CLASSIC CHROME's
# row 2 equals the X70 still family 1 of every color film (test_x100vi_hs.py); MONOCHROME's row 1 is
# the closest to the monochrome family 2, which no X100VI row equals.
HS_STOCK_COLOR, HS_STOCK_MONO = 8, 2
# Shadow map of the gain group's third set (0x31391ac; registers 0xffd06078/7c): eight u16 cfg keys, two apart:
# a, b, c0..c2 (10-bit signed), d0..d2. The factory values are 0, 171, (0, -96, 0), (256, 256, 128).
SHADOW_MAP = 0x1e145
# This body's 22 controls are the Bezier points of seven segments of b (64, 64, 128 ... 2048);
# the X100VI's 40 are thirteen (4, 4, 8, 16, 32, 64 ... 512, 512, 512, 1024, 1024). Control j sits
# at the same b as X100VI entry HS_ENTRIES[j]: X70 family 1 records equal X100VI row 2 records at
# j = 3..15 (test_x100vi_hs.py).
HS_ENTRIES = (0, 10, 13, *range(15, 28), 29, 31, 33, 35, 37, 39)
# This body's DR slots 0..3 (0x9ddd54, min(slot, 3)) take X100VI slots 2..5 (0x15fccb0; 0..2 equal).
HS_SLOT_OFFSET = 2
# Bezier segment widths over b of this body's 22 controls and of the X100VI's 40 (emulator.film_stage
# TABLE_WIDTHS). Below HS_TOE this body has two segments where the X100VI has six, and
# the transferred curve is not linear in its input, so on a metered body the inner controls there are fitted
# (hs_toe, toe_controls). The knots at b = 0, 64 and 128 are kept.
HS_BODY_WIDTHS = (64, 64, 128, 256, 512, 1024, 2048)
HS_X100VI_WIDTHS = (4, 4, 8, 16, 32, 64, 128, 256, 512, 512, 512, 1024, 1024)
HS_TOE, HS_TOE_CONTROLS = 128, (1, 2, 4, 5)
HS_CONTROL_MAX = 0x1fff        # hs_scale.c's 13-bit cap
NAMES = X100VI_NAMES + [NEUTRAL_NAME]
PROFILE_COUNT = len(NAMES)
# Transferred profiles show the X100VI 1.31 English menu names (its DAT's
# UTF-16 catalog: "CLASSIC Neg.", "ETERNA BLEACH BYPASS", "NOSTALGIC Neg.");
# no "(approx.)". Neutral bypasses film-stage transforms.
X100VI_LABELS = {'ETERNA': 'ETERNA/CINEMA', 'Classic Neg.': 'CLASSIC Neg.', 'ETERNA BLEACH': 'ETERNA BLEACH BYPASS',
                 'Nostalgic Neg.': 'NOSTALGIC Neg.', 'ACROS + Ye FILTER': 'ACROS+Ye FILTER',
                 'ACROS + R FILTER': 'ACROS+R FILTER', 'ACROS + G FILTER': 'ACROS+G FILTER'}
LABELS = [X100VI_LABELS.get(name, name) for name in X100VI_NAMES] + [NEUTRAL_NAME]
# Native enum order of the added films, as indices into NAMES: FIRST + the
# position here. Neutral keeps 19, the value builds before the ACROS films
# stored for it (FILM SIMULATION, its brackets, C1-C7 and HIDE FILMS keep film
# IDs), and the ACROS films take 20-23.
ENUM_ORDER = [0, 1, 2, 3, 4, len(X100VI_NAMES), 5, 6, 7, 8]


def enum(profile):
    return FIRST + ENUM_ORDER.index(profile)
# Picker descriptions of the added films, by slug (descriptions.json). They
# replace the X100VI's own lines, which are kept in the provenance receipts.
DESCRIPTIONS_PATH = Path(__file__).parent/'descriptions.json'
DESCRIPTIONS = json.loads(DESCRIPTIONS_PATH.read_text())['films']
DESCRIPTION_WIDTH = 22
FIRST = 14
END = 0x7ffffffe
# Films loaded from the card (editor-design.md): IDs are file-name numbers.
# Tables that stock code consults before the card is read cover every ID.
USER_FIRST, USER_LAST, USER_CAPACITY = 200, 215, 16   # one number per load slot (region size)
USER_IDS = list(range(USER_FIRST, USER_LAST + 1))
# Slugs for icon= and the built-in copy sources, in picker order.
STOCK_SLUGS = {0: 'provia', 3: 'velvia', 1: 'astia', 13: 'classic-chrome', 12: 'pro-neg-hi',
               11: 'pro-neg-std', 7: 'monochrome', 9: 'mono-ye', 8: 'mono-r', 10: 'mono-g', 5: 'sepia'}
# Icon-only films (card films may use them for icon=) and the stock films whose
# icons the FILM ICONS packs redraw.
ICON_ONLY_SLUGS = ['leica-x']
RESTYLED_SLUGS = ['monochrome', 'mono-ye', 'mono-r', 'mono-g', 'pro-neg-hi', 'pro-neg-std']
X100VI_SLUGS = ['eterna', 'classic-neg', 'bleach-bypass', 'nostalgic-neg', 'reala-ace',
                'acros', 'acros-ye', 'acros-r', 'acros-g']
# Picker row order of every static film, by slug: color films first, the
# calibrated Classic Negative among the color films, monochrome and
# sepia last; cards may request the after-color boundary. Native enums and stored values are not
# affected: rows carry their own enum (film_static_order).
PICKER_ORDER = ['provia', 'velvia', 'astia', 'classic-chrome', 'pro-neg-hi', 'pro-neg-std',
                'eterna', 'bleach-bypass', 'classic-neg', 'nostalgic-neg', 'reala-ace',
                'neutral', 'acros', 'acros-ye', 'acros-r', 'acros-g',
                'monochrome', 'mono-ye', 'mono-r', 'mono-g', 'sepia']
# Per-target picker rows: a subset of PICKER_ORDER in the target's own order;
# unlisted targets offer every static film in PICKER_ORDER.
TARGET_FILMS_PATH = Path(__file__).parent/'target_films.json'


# Measured correction of cross_camera's (Cr, Cb) chroma scales, one pair for every ported film, per sensor and
# processor (registry generation.sensor_id, generation.processor): bodies that share both share the sensor's raw
# response and the EXR II film stage the correction makes up for. Measured on the X-E2S 1.11: ported
# color films rendered from raw input on 9 X100VI scenes (29 film-scene pairs, flat blocks), pooled median Cr 0.88,
# Cb 0.84. The firmware chroma gain differs between films in Cr, so it cannot replace the measurement.
MEASURED_CHROMA = {('x-trans-ii-apsc', 'EXR Processor II'): (0.88, 0.84)}


def measured_chroma(firmware_id):
    """The body's MEASURED_CHROMA pair, by its sensor and processor; (1, 1) where none was measured."""
    from tools import firmware_registry
    generation = firmware_registry.load(firmware_id)['generation']
    return MEASURED_CHROMA.get((generation['sensor_id'], generation['processor']), (1.0, 1.0))


# Bodies that take their factory cfgdata from another body's update file. The X-E2 4.11 has the X-E2S's sensor
# (x-trans-ii-apsc), EXR Processor II, lens mount and, located in its own image, the same film tables (locate_tables).
STOCK_FROM = {'xe2-411': 'xe2s-111'}

# The still builder lib/film-engine/exr2 latches each development's film, COLOR SPACE and working codes in
# (lib/film-engine/exr2 film_still_thunk replaces its `cpy r4, r1` at +0x10). Every still pass that reads the latch needs it:
# lib/film-tables, lib/color-space's conversion to sRGB, lib/films/toe, ACROS grain and the card films' curves.
# A 'working' body without it keeps its stills' Adobe RGB working codes (X-T10 1.31 before the latch: shadows
# lifted to about 16 and a third of the chroma lost on every ported color film).
LATCH_ROUTINE, LATCH_HEAD = 'scan_compute_base_coefficients', 0x14


def still_latch(firmware_id):
    """Whether the body's located still builder starts with the reference's instructions up to the latched one."""
    stock, reference = selected_stock(firmware_id), selected_stock('x70-110')
    try:
        address = stock.symbol(LATCH_ROUTINE)
    except StockInputError:
        return False
    return stock.read(address, LATCH_HEAD) == reference.read(reference.symbol(LATCH_ROUTINE), LATCH_HEAD)

# Bodies where HIDE FILMS only filters the pickers: a hidden stock MONOCHROME (the default hidden set) still develops
# as stock MONOCHROME instead of the matching built-in ACROS (picker/provide.c). The X-T1 keeps
# MONOCHROME reachable through its stored custom banks and stock Q/Fn paths, and its users expect that stock look; the
# picker-only behaviour is the one the X-T3, X-E3 and X-E5 ports already have.
HIDDEN_MONOCHROME_STOCK = ('xt1-552',)

# lib/films indicator.c's stock shooting-display admission (indicator.c), per
# body. The anchor ids admit the standard REC display: the always-drawn
# photometry status sprite, at the shared (139,455) and (118,439) positions.
# Stock draws one of eight sprites there (every X70 1.10 ov48 sprite table that
# places 0xff000051..53 at those positions places 0xff00004f, 0xff000050 and
# 0xff0000e1..e3 at them too); the X-E2S camera drew 0xff0000e1 with the focus
# switch on S, so admitting only 051..053 lost the film icon in AF-S. The film ids are stock's generic film-sim icon, which the
# indicator withdraws and replaces with the selected film's artwork drawn at
# the icon position. Located from each body's ov48_draw_state_sprites placement
# units in the overlay48 corpus; bodies not listed keep the X70 ids.
INDICATOR_ADMISSION = {
    'x100t-111': dict(anchor=(0xff000b0a, 0xff000b0c, 0xff000b0e),
                      film=(0xff000460, 0xff000462, 0xff000464, 0xff000466, 0xff000468,
                            0xff00049b, 0xff00049e, 0xff0004a1, 0xff0004a3, 0xff0004a6),
                      icon=(322, 7)),
}
_DEFAULT_INDICATOR = dict(anchor=(0xff00004f, 0xff000050, 0xff000051, 0xff000052, 0xff000053,
                                  0xff0000e1, 0xff0000e2, 0xff0000e3),
                          film=tuple(range(0xff0000a8, 0xff0000b2)), icon=(32, 7))


def indicator_admission(firmware_id):
    """The body's film-indicator anchor ids, stock film-sim icon ids and draw position."""
    return INDICATOR_ADMISSION.get(firmware_id, _DEFAULT_INDICATOR)


def still_layout(firmware_id):
    """The body's still layout for the X100VI films.

    'working': the X100VI's own layout (M . S^-1, its 2 x 2, working codes, lib/color-space's block last at sRGB),
    which needs the still latch, the body's sensor relation S to the X100VI (sensor_relation.py) and a
    MEASURED_CHROMA calibration for its sensor and processor. On the X70, X-T10, X-E2, X-E2S and X100T every ported
    film's working recipe is the same (film-tables still/tests/test_generate.py). 'srgb': stills develop the live
    recipe in sRGB codes."""
    from tools import firmware_registry
    generation = firmware_registry.load(firmware_id)['generation']
    calibrated = (generation.get('sensor_id'), generation.get('processor')) in MEASURED_CHROMA
    return 'working' if calibrated and still_latch(firmware_id) else 'srgb'


def target_films(firmware_id, choices):
    """Static film slugs a target's pickers offer, in picker order.

    `choices` are the body's stock films as X70 film values (stock_choices). Color films
    precede Neutral and the monochrome films, so after-color card films keep
    one boundary."""
    stock = {STOCK_SLUGS[value] for value in choices}
    offered = [slug for slug in PICKER_ORDER if slug in stock or slug not in STOCK_SLUGS.values()]
    chosen = json.loads(TARGET_FILMS_PATH.read_text())['targets'].get(firmware_id, offered)
    if len(set(chosen)) != len(chosen) or not set(chosen) <= set(offered):
        raise ValueError(f'{firmware_id}: target_films.json must list known slugs once')
    if not stock <= set(chosen):
        raise ValueError(f'{firmware_id}: stock films seed the native pickers and cannot be removed')
    after = PICKER_ORDER.index(NEUTRAL_SLUG)
    color = [PICKER_ORDER.index(slug) < after for slug in chosen]
    if color != sorted(color, reverse=True):
        raise ValueError(f'{firmware_id}: color films must precede Neutral and monochrome')
    return list(chosen)


def builtin_ranges(static_slugs):
    """[first, count] native enum intervals of the offered built-in films among a target's static films."""
    enums = {slug: enum(i) for i, slug in enumerate(X100VI_SLUGS)}
    enums[NEUTRAL_SLUG] = enum(len(X100VI_SLUGS))
    ranges = []
    for value in sorted(enums[slug] for slug in static_slugs if slug in enums):
        if ranges and sum(ranges[-1]) == value:
            ranges[-1][1] += 1
        else:
            ranges.append([value, 1])
    return ranges
# Text/bitmap placeholders in the per-menu template for card-loaded rows.
ROLE_MARK, ICON_PICKER, ICON_Q = 0x70000000, 0x71000001, 0x71000002   # never stock values
# The X70 reference pickers' stock films (the most any EXR II body offers);
# each target offers its own (stock_choices).
CHOICES = [0, 3, 1, 13, 12, 11, 7, 9, 8, 10, 5]
# Six table layouts used by the seven X70 picker nodes, by stock name:
# (children, records, nodes). The BKT2 copies belong to the unlinked DRIVE
# DIAL SETTING tree (root 0x2c); the X70 shooting menu and physical DRIVE use
# BKT1. Leave those unused nodes stock.
MENUS = [(f'ui_film_picker_{n}_children', f'ui_film_picker_{n}_records', nodes)
         for n, nodes in enumerate([['ui_film_picker_0_node'], ['ui_film_picker_1_node'], ['ui_film_picker_2_node'],
                                    ['ui_film_picker_3_node'], ['ui_film_picker_4_node'],
                                    ['ui_film_picker_5_node', 'ui_film_picker_5_alternate_node']])]
# Picker node words: children at +24, records at +28 in the X70 reference
# namespace; the target descriptor selects its own offsets (X30: +32/+36).
NODE_CHILDREN, NODE_RECORDS = 24, 28
# Reference record word holding the film bitmap (X70 PROVIA 0xff00042a) in the
# pickers that also carry the name (0x3f3) and description (0x3f4) words.
PICKER_BITMAP_WORD, REFERENCE_PICKER_BITMAP = 5, 0xff00042a
# Reference picker name and description resources (X70 PROVIA): the record
# columns catalog.c reads as the film's name and the description plate's text.
REFERENCE_PICKER_NAME, REFERENCE_PICKER_DESCRIPTION = 0x3f4, 0x3f5
# The Q picker table: 80x48 bitmaps in record word 0.
Q_PICKER = ('ui_film_picker_3_children', 'ui_film_picker_3_records')


def target_menus(stock):
    """MENUS limited to the picker nodes the target has, and the absent nodes
    with the locator's reason. A node the target lacks is accepted only where
    its facts record the symbol as unresolved; a table with no node left is
    dropped. Any other missing node stays a refusal."""
    menus, absent, unresolved = [], {}, None
    for children, records, nodes in MENUS:
        present = []
        for node in nodes:
            try:
                stock.symbol(node)
            except StockInputError:
                if unresolved is None:
                    unresolved = (stock.optional_fact('mod_symbols') or {}).get('unresolved') or {}
                if node not in unresolved:
                    raise
                absent[node] = unresolved[node]
            else:
                present.append(node)
        if present:
            menus.append((children, records, present))
    if not menus:
        raise StockInputError(f'{stock.firmware_id}: the target has no film picker node')
    return menus, absent


def stock_choices(stock):
    """The body's stock films in picker order, {picker value: X70 film value}:
    the keys of its located film picker children (X70 CHOICES; the 2013 bodies
    lack CLASSIC CHROME, 13) through native_films. Emitted stock tables keep
    the picker values; slugs, icons and descriptions follow the X70 film."""
    menus, _ = target_menus(stock)
    children = stock.symbol(menus[0][0])
    values = []
    for index in range(len(STOCK_SLUGS) + 1):
        value, _ = struct.unpack('<2I', stock.read(children + 8*index, 8))
        if value == END:
            break
        values.append(value)
    else:
        values = []
    if not values or len(set(values)) != len(values):
        raise StockInputError(f'{stock.firmware_id}: film picker children list no checked stock films')
    films = native_films(stock, values, Q_PICKER if any(m[1] == Q_PICKER[1] for m in menus) else None)
    if not set(films.values()) <= set(STOCK_SLUGS):
        raise StockInputError(f'{stock.firmware_id}: film picker children list no checked stock films')
    return films


# Enumeration records: value plus availability flags (X70 23, X30 26), ending with
# END, and the setting-code word that points at each table.
AVAILABILITY = [(f'ui_film_availability_{n}', f'ui_film_availability_{n}_slot') for n in range(4)]
# Every stock resource bound in the draw/layout path. Do not extend
# ov48b_resource_record (1b3d1c0): supplementary strings bypass its catalog.

def parent_icon_records(rows, icons):
    """Change only parent values; retain native picker names and descriptions."""
    if len(rows) != len(icons):
        raise ValueError('Film parent icon records do not match the catalog')
    for row, icon in zip(rows, icons):
        if not 0xff000000 <= icon < 0xffffffff:
            raise ValueError('Film parent value requires a vector resource')
        row[0] = icon


# Inline slug bytes of each .x70mod.walkthrough_film_icons record.
WALKTHROUGH_NAME_BYTES = 16


def eterna_bleach_second(entries):
    """List order only (editor sources, icon names): ETERNA BLEACH directly after ETERNA.
    Enums, stored values and slugs keep the X100VI profile order."""
    slug = lambda entry: entry['slug'] if isinstance(entry, dict) else entry[0]
    entries = list(entries)
    bleach = next(e for e in entries if slug(e) == 'bleach-bypass')
    entries.remove(bleach)
    entries.insert(next(i for i, e in enumerate(entries) if slug(e) == 'eterna') + 1, bleach)
    return entries


def sha(data):
    return hashlib.sha256(data).hexdigest()


def catalog_allocation(firmware_id):
    """Select films' shared-catalog ranges from the chosen firmware limits."""
    stock = selected_stock(firmware_id)
    text = stock.fact('menu_supplementary_resources')
    bitmap = stock.fact('menu_resources')
    facts = stock.document['facts']
    if (facts['menu_supplementary_resources']['locator'] != 'supplementary_resources.locate'
            or facts['menu_resources']['locator'] != 'menu_layout.resources'):
        raise StockInputError('Films catalog limits lack their getter locators')
    if not isinstance(text, dict) or not isinstance(bitmap, dict):
        raise StockInputError('Films catalog limits are not located')
    try:
        plan = plan_allocations(text['last_id'], bitmap['last_index'])
    except (KeyError, ValueError) as error:
        raise StockInputError('Films catalog limits cannot be allocated: ' + str(error)) from error
    native_ui = ROOT/'decomp/mods/lib/native_ui.py'
    stock.inputs[str(native_ui.relative_to(ROOT))] = sha(native_ui.read_bytes())
    return plan[NativeCatalogOwner.FILMS], stock.inputs


def cfg_body(firmware_id):
    """The body whose factory cfgdata holds a body's stock films: X70 1.10 unless FACTORY_CFG knows a closer one."""
    body = STOCK_FROM.get(firmware_id, firmware_id)
    return body if body in FACTORY_CFG else 'x70-110'


def stock_film_sources(firmware_id):
    """(Firmware, Cfg) whose stock films the recipes start from: cfg_body's factory cfgdata with the film tables
    located in the body's own image, or X70 1.10's of both."""
    from tools import firmware_registry
    source = cfg_body(firmware_id)
    if source == 'x70-110':
        return Firmware(DEFAULT_ELF), factory_cfg(source)
    target = Firmware.from_regions(firmware_registry.regions(firmware_registry.load(firmware_id)))
    target.tables = locate_tables(Firmware(DEFAULT_ELF), target)
    return target, factory_cfg(source)


def evaluate(curve, x):
    exps = curve.get('segment_exponents', curve.get('segments'))
    points = curve.get('points_u14', curve.get('points'))
    widths, total, ends = _segment_layout(tuple(exps))
    x *= total
    i = min(bisect.bisect_right(ends, x), len(widths) - 1)
    start = 0 if i == 0 else ends[i - 1]
    width = widths[i]
    t = (x-start)/width
    u = 1-t
    p = points[3*i:3*i+4]
    return u**3*p[0] + 3*u*u*t*p[1] + 3*u*t*t*p[2] + t**3*p[3]


@functools.lru_cache(maxsize=128)
def _segment_layout(exponents):
    widths = tuple(2**exponent for exponent in exponents)
    total, start = sum(widths), 0
    ends = []
    for width in widths:
        start += width
        ends.append(start)
    return widths, total, tuple(ends)


def gray_lightness(u14):
    """CIELAB L* of the sRGB gray with this u14 output code."""
    v = max(0.0, min(1.0, u14/16383))
    y = v/12.92 if v <= 0.04045 else ((v+0.055)/1.055)**2.4
    return 116*y**(1/3) - 16 if y > (6/29)**3 else y*24389/27


def gray_code(lightness):
    """The u14 output code of the sRGB gray with this L* (gray_lightness^-1)."""
    y = ((lightness+16)/116)**3 if lightness > 8 else lightness*27/24389
    y = max(0.0, min(1.0, y))
    return 16383*(12.92*y if y <= 0.0031308 else 1.055*y**(1/2.4) - 0.055)


def shadow_map(image):
    """The X100VI shadow map on a 14-bit tone curve output y: y - 32 c, with c in 1/512 of full scale the lower of
    two lines, the fall from c0 at a toward c1 at b and the return to c2 at b at d2/1024 per count. The block is
    fixed function, so this is a reading of the fields, not of code; it is the one that fits every film on X100VI
    JPEG pairs with nothing measured."""
    a, b, c0, c1, c2, _, _, d2 = (image.cfg_value(SHADOW_MAP + 2*i, 2) for i in range(8))
    c0, c1, c2 = ((c ^ 0x200) - 0x200 for c in (c0, c1, c2))
    if not (a == 0 < b and c0 == c2 == 0 and 0 < -c1 < b and d2 > 0):
        raise ValueError('X100VI shadow map is not the form this model reads')
    return lambda y: y - 32*max(0.0, min(-c1*y/32/b, (b - y/32)*d2/1024))


# The X100VI 1.31 color-space block (block 34 of the back develop pass, after every film stage; off at COLOR SPACE
# Adobe RGB): working (Adobe RGB) codes -> sRGB codes through stored curve 12 (0x1c77598, decode), a Q10 3 x 3 (read
# by execution, not stored data) and stored curve 13 (0x1c775e4, encode). Ported films develop stills in that working encoding and lib/color-space applies the block.
WORKING_DECODE, WORKING_ENCODE = 12, 13
WORKING_TO_SRGB_Q10 = ((1432, -408, 0), (0, 1024, 0), (0, -44, 1068))


def working_gray(engine):
    """The block on a gray: working u14 code -> sRGB u14 code. The 3 x 3's rows sum to 1, so a gray stays gray."""
    if any(sum(row) != 1024 for row in WORKING_TO_SRGB_Q10):
        raise ValueError('Color-space 3 x 3 does not keep grays')
    decode, encode = (engine['curves'][i] for i in (WORKING_DECODE, WORKING_ENCODE))
    if any(evaluate(curve, j/4096) > evaluate(curve, (j+1)/4096) for curve in (decode, encode) for j in range(4096)):
        raise ValueError('X100VI color-space curves are not monotonic')
    return lambda y: evaluate(encode, max(0.0, min(1.0, evaluate(decode, max(0.0, min(1.0, y/16383)))/16383)))


def working(port):
    """A ported curve's working codes: port's input mapping through the block's gray path, the film curve's output as
    it is (the block later encodes it)."""
    return lambda curve, x: max(0.0, min(16383.0, evaluate(curve, port.source_input(x))))


def transfer(source, target, tone, shadow):
    """Maps a source-body film curve onto this body's input.

    shadow is the source body's map of every film's curve output (shadow_map). The source PROVIA frame already
    carries it, so the source input is read through its inverse and the film curve's output goes through it. A
    film whose curve starts above 0 (ETERNA) then renders darker there, as the camera does.

    tone is the body's calibration (tone_curve: dL at L*, this
    body's PROVIA L* minus the X100VI-equivalent L*). An input x of this body
    is the source-body input whose source PROVIA renders this body's PROVIA
    at x with dL taken out: source^-1(target(x) - dL). The film curve is
    evaluated there, so a ported film renders what the source body renders
    for the same scene.
    """
    if any(evaluate(source, j/4096) > evaluate(source, (j+1)/4096) for j in range(4096)):
        raise ValueError('Source PROVIA curve is not monotonic')
    knots, shifts = tone

    def dl(lightness):
        if lightness <= knots[0]:
            return shifts[0]
        if lightness >= knots[-1]:
            return shifts[-1]
        i = bisect.bisect_right(knots, lightness) - 1
        return shifts[i] + (shifts[i+1]-shifts[i])*(lightness-knots[i])/(knots[i+1]-knots[i])

    def inverse(f, y, high):
        low = 0.0
        for _ in range(48):
            middle = (low+high)/2
            low, high = (middle, high) if f(middle) < y else (low, middle)
        return (low+high)/2

    @functools.lru_cache(maxsize=None)
    def source_input(x):
        lightness = gray_lightness(evaluate(target, x))
        y = inverse(shadow, gray_code(lightness - dl(lightness)), 16383.0)
        return inverse(lambda v: evaluate(source, v), y, 1.0)

    def port(curve, x):
        return max(0.0, min(16383.0, shadow(max(0.0, min(16383.0, evaluate(curve, source_input(x)))))))
    port.source_input = source_input
    return port


# Bodies whose tone calibration comes from firmware (metered_tone); the others use tone_calibration's measured curves.
METERED_BODIES = ('xe2s-111', 'xe2-411', 'x70-110', 'xt10-131', 'x100t-111')


def provia_curve(film_fw, cfg):
    """A body's stock PROVIA tone curve (curve A, kind 0, DR slot 1)."""
    curve = stock_curve(film_fw, stock_recipe(film_fw, cfg, 0, 0)['tone_curve_selectors'][0]['curve_a_by_dr_slot'][1])
    if not curve['found']:
        raise ValueError('No stock PROVIA curve')
    return dict(segments=curve['segment_log2'], points=curve['points'])


def x100vi_curve(engine, enum):
    """The one tone curve of an X100VI film."""
    ids = {i for t in engine['films'][enum]['tone'] for triplet in t['curve_ids_by_remap_slot'] for i in triplet}
    if len(ids) != 1:
        raise ValueError(f'X100VI film {enum} needs kind/DR/channel-specific curves')
    return engine['curves'][ids.pop()]


@functools.lru_cache(maxsize=None)
def metered_tone(firmware_id):
    """The body's tone_calibration.metered against the X100VI, from both firmwares, or None for a body not in
    METERED_BODIES. The X100VI's gray chain ends in its color-space block (working_gray)."""
    if firmware_id not in METERED_BODIES:
        return None
    from emulator import film_stage
    image, _, _ = x100vi_source()
    engine = recover(image)
    row = hs_records(image)(PROVIA_HS_ROW, HS_ANCHOR_BANDS[0], 0, HS_DR100_SLOT)
    x100vi, body = x100vi_curve(engine, 0), provia_curve(*stock_film_sources(firmware_id))
    return tone_calibration.metered(
        tone_calibration.gray_chain(provia_neutral(firmware_id), film_stage.TABLE_WIDTHS, functools.partial(evaluate, body)),
        tone_calibration.gray_chain(row, HS_X100VI_WIDTHS, functools.partial(evaluate, x100vi), working_gray(engine)),
        gray_lightness)


def tone_curve(firmware_id):
    """(L*, dL) knots of the body's tone calibration: metered_tone's, else its measured curve."""
    metered = metered_tone(firmware_id)
    return tone_calibration.measured(firmware_id) if metered is None else (metered['L'], metered['dL'])


def fit(curves, port):
    """Nine-segment fit of the mean of port(curve, x) over the curves, over
    normalized input. Preserve eight native breakpoints; merge the last two
    modern pieces."""
    exps = ([0, 0, 1, 2, 3, 4, 5, 6, 7] if
            curves[0]['segment_exponents'][0] == 1 else
            [2, 2, 3, 4, 5, 5, 5, 6, 6])
    target = lambda x: sum(port(c, x) for c in curves)/3
    points, start = [round(target(0))], 0
    for e in exps:
        width = 2**e/256
        p0, p3 = points[-1], round(target(start+width))
        aa = ab = bb = ay = by = 0.0
        for j in range(1, 513):
            t = j/513
            a, b = 3*(1-t)**2*t, 3*(1-t)*t*t
            y = target(start+width*t) - (1-t)**3*p0 - t**3*p3
            aa += a*a; ab += a*b; bb += b*b; ay += a*y; by += b*y
        det = aa*bb-ab*ab
        controls = [round((ay*bb-by*ab)/det), round((by*aa-ay*ab)/det)]
        points.extend([max(0, min(16383, v)) for v in controls] + [p3])
        start += width
    result = dict(segments=exps, points=points)
    result['max_target_error_u14'] = max(abs(evaluate(result, j/8192)-target(j/8192))
                                         for j in range(8193))
    result['max_channel_error_u14'] = max(abs(evaluate(result, j/8192)-port(c, j/8192))
                                          for j in range(8193) for c in curves)
    return result


def hs_rows(image, film):
    """The film's highlight/shadow row per tone kind 0-4 (HS_ROW_TABLE)."""
    return [image.cfg_value(image.u32(HS_ROW_TABLE + (kind*20 + film['processing_index'])*4))
            for kind in range(5)]


def x100vi_inputs(image, engine, film):
    """The film's exact X100VI 1.31 inputs (plain still, zero DR branch)."""
    ids = film['tone'][0]['curve_ids_by_remap_slot'][0]
    bands = film['luma_bands'][0]
    out = dict(curves=[dict(id=i, segments=engine['curves'][i]['segment_exponents'],
                            points=engine['curves'][i]['points_u14']) for i in ids],
               matrix=film['colour_matrix']['coefficients']['q10'],
               chroma=film['chroma_matrix']['coefficients']['q10_builder_order'],
               luma_bands=dict(enabled=bands['enabled'], bounds=bands['boundaries']['raw'],
                               corrections=bands['values']['corrections'], gains=bands['values']['gains_x256']),
               extended_color=dict(enabled=film['extended_colour']['enabled'],
                                   banks=[dict(selector=b['selector'], codes=b['codes']['raw'],
                                               values=b['values']['signed_builder_values'])
                                          for b in film['extended_colour']['banks']]),
               highlight_shadow_rows=hs_rows(image, film),
               gain_mode=image.cfg_value(image.u32(GAIN_MODE + film['processing_index']*4)))
    if film['enum'] == 22:
        r = engine['reala_selective_colour']
        h = r['headers'][0]
        out['reala_selective_color'] = dict(
            enabled=r['neutral_enable'], header_selector=h['selector'], header=h['values']['signed_values'],
            boundaries=h['boundaries']['raw'], tint_gains=r['neutral_tint_gains'],
            rows=[dict(codes=x['codes']['raw'], primary=x['primary']['signed_values'],
                       secondary=x['secondary']['signed_values']) for x in r['profiles'][0]['rows']])
    return out


def after_stage(inputs):
    """Firmware stages of the film that this body runs after its film stage. REALA ACE's selective-color group is
    lib/color-chrome's REALA ACE bank at COLOR CHROME OFF / FX BLUE OFF, which the camera folds into the film's
    table (lib/film-tables) or applies as its own pass, and film_tables fits the table on top of; fails unless
    that bank is this firmware's group."""
    group = inputs.get('reala_selective_color')
    if group is None:
        return {}
    chrome = firmware_tables()
    rows = [r['codes'] + r['primary'] + r['secondary'] for r in group['rows']]
    bank = chrome['reala_ace']['00']
    if (group['enabled'] != 1 or rows != bank['rows'] or group['header'] != bank['header']
            or group['boundaries'] != chrome['boundaries'] or group['tint_gains'] != [512, 512]):
        raise ValueError('REALA ACE selective color differs from lib/color-chrome\'s REALA ACE bank')
    return dict(reala_selective_color='lib/color-chrome REALA ACE bank, COLOR CHROME OFF / FX BLUE OFF')


def body_chroma(q10):
    """The X100VI's chroma 2 x 2 (recipe order CrCr, Cr<-Cb, Cb<-Cr, CbCb, Q10) as this body's. The X100VI applies it to
    (Cr, Cb) after RGB -> YCbCr (0x3139988); this body applies it to (R - Y, B - Y) and scales Cr by 730 and Cb by 578
    (/1024) after. The diagonal terms are the same on both; a cross term takes the ratio of the two scales."""
    c0, c1, c2, c3 = q10
    return [c0, round(c1*578/730), round(c2*730/578), c3]


def sensor_matrix(q10, sensor):
    """The X100VI film matrix M on this body's sensor: M . S^-1, with S this body's white-balanced sensor RGB from the
    X100VI's (sensor_relation.py; rows sum to 1, so neutrals stay neutral). Rounded to Q10 keeping each
    row's sum, as cross_camera does."""
    import numpy as np
    m = np.asarray(q10, float).reshape(3, 3) @ np.linalg.inv(np.asarray(sensor, float))
    out = []
    for row in m:
        q = [round(v) for v in row]
        q[max(range(3), key=lambda j: abs(row[j]))] += round(sum(row)) - sum(q)
        out.extend(q)
    return out


def ported_matrix(mapping, film):
    """The film's Q10 matrix on this body. Color films go through the cross-camera mapping. Monochrome films (ACROS
    and its filters) keep the X100VI matrix M unmapped: the mapping is fitted on color films, and both bodies' film
    stages read white-balanced sensor RGB. The X100VI's monochrome mode is its color pipeline with chroma 0: the
    matrix, the curve per channel, then the still BT.601 luma (0x365a5c0 selector 1, this body's fixed 306, 601,
    117), so Y = w601 . curve(M x). On the X100VI studio RAF that law leaves 1.9 levels rms on saturated colors
    against 3.9 for one Rec. 709 gray before the curve, and on this body's sensor it gives the filters 1.01, 1.01,
    1.04 of the X100VI's effect against 1.10, 1.20, 0.95."""
    q10 = film['colour_matrix']['coefficients']['q10']
    return list(q10) if 14 <= film['enum'] <= 17 else mapping.matrix(q10)


def lost_structure(film, curves, tone, mono):
    """What of the film's X100VI inputs this body's film stage cannot hold. The film's table (lib/film-tables) and,
    for the gain row, lib/films/toe carry what a later still pass can."""
    lost = dict(tone=dict(source=f"{len(curves)} curves (ids {', '.join(str(c['id']) for c in curves)}), "
                                 f"{len(curves[0]['points_u14'])} points, {len(curves[0]['segment_exponents'])} segments",
                          kept='one curve, 28 points, 9 segments',
                          max_target_error_u14=round(tone['max_target_error_u14'], 1),
                          max_channel_error_u14=round(tone['max_channel_error_u14'], 1)),
                highlight_shadow='the X100VI row is sampled at this body\'s 22 controls (HS_ENTRIES); where '
                                 'lib/films/toe is built, a still\'s luma lookup carries its own 40 controls',
                shadow_map='composed into the tone curve: it is the X100VI color-space block\'s gray path '
                           '(shadow_map; working_gray on a working-code still)')
    banks = film['extended_colour']['banks']
    if film['extended_colour']['enabled'] and banks[0]['selector']:
        selector = banks[0]['selector']
        lost['extended_color_bank0'] = (f'selector {selector} not applied: it acts on chroma only, and a monochrome film has none'
                                        if mono else
                                        f'selector {selector} not applied: this film stage has no hue-windowed chroma gain'
                                        '; the film\'s table (lib/film-tables) carries it')
    if film['extended_colour']['enabled'] and banks[1]['selector']:
        lost['extended_color_bank1'] = f"selector {banks[1]['selector']} dropped"
    if 14 <= film['enum'] <= 17:
        lost['acros_stages'] = 'ACROS-only stages (flag +0x134) not decoded; not ported'
    return lost


@functools.lru_cache(maxsize=None)
def bezier_basis(widths):
    """(4096, 3 len(widths) + 1) matrix of the engine's piecewise cubic Bezier over b in its controls
    (emulator.film_stage.bezier without its final rounding)."""
    import numpy as np
    b = np.arange(4096)
    basis = np.zeros((4096, 3*len(widths) + 1))
    basis[:, -1] = 1.0
    start = 0
    for k, n in enumerate(widths):
        m = (b >= start) & (b < start + n)
        t = (((b[m] - start) << 9) // n) / 512
        u = 1 - t
        basis[m] = 0
        basis[m, 3*k:3*k+4] = np.stack([u**3, 3*u*u*t, 3*u*t*t, t**3], 1)
        start += n
    return basis


def hs_toe(firmware_id, image, engine):
    """What hs_tables needs to carry a ported row's toe onto a body, or None for a body without a metered
    calibration (metered_tone): e, the X100VI's input over this body's for the same metered scene; the
    body's PROVIA gain table per DR slot; and transfer()'s map of this body's curve input to the X100VI's with
    the body's PROVIA curve level, sampled densely near 0."""
    metered = metered_tone(firmware_id)
    if metered is None:
        return None
    import numpy as np
    target = provia_curve(*stock_film_sources(firmware_id))
    # The gray chain ends in the X100VI's color-space block (working_gray), as the metered calibration's does.
    port = transfer(x100vi_curve(engine, 0), target, tone_curve(firmware_id), working_gray(engine))
    body_input = np.linspace(0.0, 1.0, 2049)**2
    return dict(exposure=metered['e'], tables=[provia_neutral(firmware_id, slot) for slot in range(4)],
                body_input=body_input,
                x100vi_input=np.maximum.accumulate([port.source_input(float(x)) for x in body_input]),
                level=np.array([evaluate(target, float(x)) for x in body_input]))


def toe_controls(record, provia, table, toe):
    """A ported row's anchor record as this body's 22 controls: the body's PROVIA table times the record over
    the X100VI PROVIA record at HS_ENTRIES, except HS_TOE_CONTROLS. The X100VI curve input of a gray x is
    e x row(e x)/512; the body table that gives the transferred curve that input is 512 body_input(...)/x, and
    the inner toe controls are the least squares of the body's Bezier against it over b < HS_TOE (relative
    error, weighted by the body PROVIA curve's level per log input; controls within the 13-bit cap)."""
    import numpy as np
    from scipy.optimize import lsq_linear
    controls = np.array([table[j]*record[i]/provia[i] for j, i in enumerate(HS_ENTRIES)])
    b = np.arange(1, HS_TOE)
    x = b/4095
    row = np.interp(toe['exposure']*b, np.arange(4096), bezier_basis(HS_X100VI_WIDTHS) @ np.asarray(record, float))
    ideal = 512*np.interp(toe['exposure']*x*row/512, toe['x100vi_input'], toe['body_input'])/x
    stage = x*ideal/512
    level = lambda s: np.interp(s, toe['body_input'], toe['level'])
    weight = (level(stage*1.01) - level(stage/1.01))/0.02/64 + 0.05
    basis = bezier_basis(HS_BODY_WIDTHS)[b]/ideal[:, None]*weight[:, None]
    fitted = list(HS_TOE_CONTROLS)
    kept = [j for j in range(len(controls)) if j not in fitted]
    controls[fitted] = lsq_linear(basis[:, fitted], weight - basis[:, kept] @ controls[kept],
                                  bounds=(1, HS_CONTROL_MAX)).x
    return controls


def hs_records(image):
    """by_band(row, band, pair, slot): the X100VI record (40 u16, 512 = x1) a row selects for a band's A (pair 0)
    or B record at this body's DR slot."""
    u32, cfg = image.u32, image.cfg_value
    records = {}
    for i in range(u32(HS_RECORD_COUNT)):
        raw = image.read(HS_RECORDS + i*0x54, 0x54)
        records[struct.unpack_from('<I', raw)[0]] = struct.unpack_from('<40H', raw, 4)

    def by_band(row, band, pair, slot):
        selector = cfg(u32(HS_SELECTORS + ((row-1)*4 + band)*4 + pair*0x1f0))
        return records[cfg(u32(HS_RECORD_IDS + ((selector-1)*7 + slot + HS_SLOT_OFFSET)*4))]
    return by_band


def toe_carry(record, toe):
    """An X100VI record carried into this body's input, as 40 controls on the X100VI's own segments. The body
    table that gives the transferred curve the X100VI's input for a gray at b is
    512 body_input(e x row(e b)/512)/x (toe_controls' ideal); its value at each segment's ends is kept and the two
    inner controls of a segment are the least squares of the Bezier against it over the segment's b (relative
    error). Nothing but the record and the body's calibration (hs_toe) is read."""
    import numpy as np
    b = np.arange(4096)
    x = np.maximum(b, 1)/4095
    row = np.interp(np.minimum(toe['exposure']*b, 4095), b, bezier_basis(HS_X100VI_WIDTHS) @ np.asarray(record, float))
    ideal = 512*np.interp(np.minimum(toe['exposure']*x*row/512, 1), toe['x100vi_input'], toe['body_input'])/x
    ideal[0] = ideal[1]
    controls, start = np.zeros(len(record)), 0
    for k, n in enumerate(HS_X100VI_WIDTHS):
        a, d = ideal[start], ideal[min(start + n, 4095)]
        inner = np.arange(start + 1, start + n)
        t = (inner - start)/n
        u = 1 - t
        basis = np.stack([3*u*u*t, 3*u*t*t], 1)/ideal[inner, None]
        controls[3*k], controls[3*k + 3] = a, d
        controls[3*k + 1:3*k + 3] = np.linalg.lstsq(basis, 1 - (u**3*a + t**3*d)/ideal[inner], rcond=None)[0]
        start += n
    return [int(v) for v in np.clip(np.rint(controls), 0, 0xffff)]


def toe_rows(image, rows, toe):
    """(carried, strong, split) for lib/films/toe: carried[row][slot][anchor] the X100VI records of each row of
    `rows` at HIGHLIGHT / SHADOW -2, 0, +2 and +4 through toe_carry, strong[row] the row's D RANGE PRIORITY STRONG
    record likewise, split[slot] the first control HIGHLIGHT sets (of the 40). Empty without `toe` (a body with no
    metered calibration)."""
    if toe is None:
        return [], [], [0]*4
    by_band = hs_records(image)
    carried = [[[toe_carry(by_band(row, HS_ANCHOR_BANDS[tone], 0, slot), toe) for tone in (-2, 0, 2, 4)]
                for slot in range(4)] for row in rows]
    strong = [toe_carry(by_band(row, HS_STRONG_BAND, 1, HS_DR400_SLOT), toe) for row in rows]
    split = []
    for slot in range(4):
        firsts = {image.cfg_value(image.u32(HS_SPLIT + ((row-1)*7 + slot + HS_SLOT_OFFSET)*4)) for row in rows}
        if len(firsts) != 1:
            raise ValueError('X100VI highlight/shadow split differs between rows')
        split.append(firsts.pop())
    return carried, strong, split


def hs_tables(image, processing_indices, toe=None):
    """(rows, film_rows, ratio, split, strong): the X100VI highlight/shadow rows of the given films (plain
    still), each film's index into them, ratio[row][slot][k][j] at HS_ENTRIES[j], Q10: k 0 and 1 the
    -2 and +2 anchor records over the neutral one, k 2 the +4 anchor over the +2 one, k 3 the row's
    neutral record over PROVIA's (row 1: the film's own base gain at H/S 0, x100vi-stage-audit 3a);
    the first highlight control per slot; and strong[row][j], Q10, the row's own D RANGE PRIORITY STRONG
    record (DR400 code 0) over its DR400 -2/-2 record, so STRONG on the row's -2/-2 table is the X100VI's. Every other step blends two neighboring anchors linearly
    (0x31388f8, weights 0x365f250). With `toe` (hs_toe), every anchor of a ported row takes its inner toe
    controls from toe_controls, as the same ratios; the rows of HS_STOCK_COLOR and HS_STOCK_MONO extend this
    body's own curves and stay sampled."""
    u32, cfg = image.u32, image.cfg_value
    film_rows = [cfg(u32(HS_ROW_TABLE + index*4)) for index in processing_indices]
    rows = sorted(set(film_rows))
    if cfg(u32(HS_ROW_TABLE)) != PROVIA_HS_ROW:
        raise ValueError('X100VI PROVIA no longer uses highlight/shadow row 1')
    by_band = hs_records(image)

    def record(row, tone, slot):
        return by_band(row, HS_ANCHOR_BANDS[tone], 0, slot)
    ratio = [[[[round(1024*record(row, tone, slot)[i]/record(row, base, slot)[i]) for i in HS_ENTRIES]
               for tone, base in ((-2, 0), (2, 0), (4, 2))]
              + [[round(1024*record(row, 0, slot)[i]/record(PROVIA_HS_ROW, 0, slot)[i]) for i in HS_ENTRIES]]
              for slot in range(4)] for row in rows]
    split = []
    for slot in range(4):
        firsts = {cfg(u32(HS_SPLIT + ((row-1)*7 + slot + HS_SLOT_OFFSET)*4)) for row in rows}
        if len(firsts) != 1:
            raise ValueError('X100VI highlight/shadow split differs between rows')
        split.append(HS_ENTRIES.index(firsts.pop()))
    strong = [[round(1024*by_band(row, HS_STRONG_BAND, 1, HS_DR400_SLOT)[i]/record(row, -2, HS_DR400_SLOT)[i])
               for i in HS_ENTRIES] for row in rows]
    stock = {cfg(u32(HS_ROW_TABLE + index*4)) for index in (HS_STOCK_COLOR, HS_STOCK_MONO)}
    for n, row in enumerate(rows if toe else ()):
        if row in stock:
            continue
        for slot in range(4):
            provia, table = record(PROVIA_HS_ROW, 0, slot), toe['tables'][slot]
            fit = {tone: toe_controls(record(row, tone, slot), provia, table, toe) for tone in (-2, 0, 2, 4)}
            # STRONG's record passes the 13-bit cap in the toe, where a capped fit is further from the X100VI
            # than the capped record: its controls stay the record's.
            fit['strong'] = [min(HS_CONTROL_MAX, table[j]*by_band(row, HS_STRONG_BAND, 1, slot)[i]/provia[i])
                             for j, i in enumerate(HS_ENTRIES)]
            for j in HS_TOE_CONTROLS:
                over = lambda a, b: min(0xffff, round(1024*a[j]/b[j]))
                ratio[n][slot][0][j], ratio[n][slot][1][j] = over(fit[-2], fit[0]), over(fit[2], fit[0])
                ratio[n][slot][2][j], ratio[n][slot][3][j] = over(fit[4], fit[2]), over(fit[0], table)
                if slot == HS_DR400_SLOT:
                    strong[n][j] = over(fit['strong'], fit[-2])
    return rows, [rows.index(r) for r in film_rows], ratio, split, strong


def engine_rows(firmware_id, image, engine):
    """hs_tables of the ported films, then the two stock rows, on this body: what lib/film-engine/exr2 carries and
    the recipes' gain_source indexes. `toe` is hs_toe's calibration."""
    metered_toe = hs_toe(firmware_id, image, engine)
    return (*hs_tables(image, [engine['films'][e]['processing_index'] for e in X100VI_ENUMS]
                       + [HS_STOCK_COLOR, HS_STOCK_MONO], metered_toe), metered_toe)


def calibration_inputs():
    """What tone_curve and sensor_relation read besides firmware."""
    return {str(path.relative_to(ROOT)): sha(path.read_bytes())
            for path in (sensor_relation.RELATIONS, tone_calibration.MEASURED)}


def neutral_recipe(source):
    """Identity tone, matrix and chroma with neutral luma-band controls."""
    segments = list(source['segments'])
    points = [0]
    start = 0
    for exponent in segments:
        width = 2**exponent / 256
        points.extend(round(x * 16383) for x in
                      (start + width/3, start + 2*width/3, start + width))
        start += width

    return dict(slug=NEUTRAL_SLUG,
                matrix=[1024, 0, 0, 0, 1024, 0, 0, 0, 1024],
                chroma=[1024, 0, 0, 1024],
                bounds=list(source['bounds']), corrections=[0] * 5,
                gains=[256] * 5, segments=segments,
                gain_source=GAIN_UNITY, points=points)


def numbers(values):
    return '{' + ','.join(hex(v) if v >= 2**31 else str(v) for v in values) + '}'


def generate(out, firmware_id):
    out.mkdir(parents=True, exist_ok=True)
    admission = indicator_admission(firmware_id)
    catalog, catalog_inputs = catalog_allocation(firmware_id)
    TEXT_FIRST, BITMAP_FIRST, TEXT_CAPACITY, BITMAP_CAPACITY = catalog
    image, inverted, cache = x100vi_source()
    descriptions = ui_assets.descriptions(inverted)
    engine = recover(image)
    fw = Firmware(DEFAULT_ELF)
    stock = selected_stock(firmware_id)
    menus, absent_nodes = target_menus(stock)
    films = stock_choices(stock)       # picker value -> X70 film value
    choices = list(films)
    c = ['#include "x70mod.h"', '#include "film_sims.h"',
         'const struct film_recipe film_recipes[FILM_COUNT] = {']
    # Built-in copy sources for card films and the editor, in picker order,
    # from the target body's own stock films when its factory cfgdata is known.
    film_fw, cfg = stock_film_sources(firmware_id)

    def stock_source(film, value=None):
        """The recipe of X70 film value `film` (the film firmware's code), stored as picker value `value`."""
        r = stock_recipe(film_fw, cfg, film, 0)
        t = stock_curve(film_fw, r['tone_curve_selectors'][0]['curve_a_by_dr_slot'][1])
        if not t['found']:
            raise ValueError(f'No stock curve for film {film}')
        bands = r['luma_band_preset'] or dict(bytes=[0, 0, 0, 0], u16=[0]*5 + [0xfe]*5)
        return dict(slug=STOCK_SLUGS[film], value=film if value is None else value, matrix=r['color_matrix']['q10'],
                    chroma=r['chroma_matrix']['q10'], bounds=bands['bytes'],
                    corrections=[(v & 0x7ff) - 0x800 if v & 0x400 else v & 0x7ff for v in bands['u16'][:5]],
                    gains=bands['u16'][5:], segments=t['segment_log2'], points=t['points'],
                    curve_id=t['id'], gain_source=film+1 if film else 0)
    stock_sources = [stock_source(films[value], value) for value in choices]
    neutral = neutral_recipe(next(source for source in stock_sources if source['slug'] == 'provia'))

    # Films both engines ship carry the X100VI inputs onto this body: color
    # through cross_camera.py, tone through transfer() with this body's
    # calibration. X100VI enums are stock codes: PROVIA, ASTIA, Velvia,
    # PRO Neg Std, PRO Neg Hi, Classic Chrome.
    shared_codes = (0, 1, 3, 11, 12, 13)
    by_slug = {source['slug']: source for source in stock_sources}
    # The mapping is a property of the film firmware's recipes, so a shared
    # film the body's pickers lack (the 2013 bodies' CLASSIC CHROME) still
    # pairs through the film firmware's own recipe.
    mapping = cross_camera.Mapping([
        (by_slug.get(STOCK_SLUGS[code]) or stock_source(code), dict(matrix=engine['films'][code]['colour_matrix']['coefficients']['q10'],
                                         chroma=engine['films'][code]['chroma_matrix']['coefficients']['q10_builder_order']))
        for code in shared_codes], measured_chroma(firmware_id))
    tone = tone_curve(firmware_id)
    port = transfer(x100vi_curve(engine, 0), by_slug['provia'], tone, shadow_map(image))
    still_port = working(transfer(x100vi_curve(engine, 0), by_slug['provia'], tone, working_gray(engine)))
    sensor = sensor_relation.sensor_relation('x100vi-131', firmware_id) if still_layout(firmware_id) == 'working' else None
    film_hs_rows, hs_ratio = engine_rows(firmware_id, image, engine)[1:3]
    x100vi_profiles = []
    for index, name in enumerate(X100VI_NAMES):
        film = engine['films'][X100VI_ENUMS[index]]
        ids = film['tone'][0]['curve_ids_by_remap_slot'][0]
        if any(triplet != ids for t in film['tone'] for triplet in t['curve_ids_by_remap_slot']):
            raise ValueError('Film needs kind/DR-specific curves')
        bands = film['luma_bands'][0]
        if any(v['boundaries']['raw'] != bands['boundaries']['raw'] or
               v['values']['corrections'] != bands['values']['corrections'] or
               v['values']['gains_x256'] != bands['values']['gains_x256'] for v in film['luma_bands']):
            raise ValueError('Film needs branch-specific luma-band inputs')
        curves = [engine['curves'][i] for i in ids]
        mono = image.cfg_value(image.u32(GAIN_MODE + film['processing_index']*4)) == 1
        tone_fit = fit(curves, port)
        corrections = bands['values']['corrections']
        gains = bands['values']['gains_x256'] if bands['enabled'] else [254]*5
        matrix = ported_matrix(mapping, film)
        chroma = mapping.chroma(body_chroma(film['chroma_matrix']['coefficients']['q10_builder_order']))
        recipe = dict(matrix=matrix, chroma=chroma,
                      bounds=bands['boundaries']['raw'], corrections=corrections, gains=gains, **tone_fit)
        if any(not -4096 <= v <= 4095 for v in recipe['matrix'] + recipe['chroma']):
            raise ValueError('Coefficient cannot fit X70 signed parameter')
        recipe['gain_source'] = GAIN_X100VI_ROW + film_hs_rows[index]
        # Stills develop the X100VI's own layout: its matrix on this body's sensor (M . S^-1), its 2 x 2, COLOR and
        # bands as stored, the curve's output in working codes; every CPU film stage acts on them, and
        # lib/color-space's block is the last pass at COLOR SPACE sRGB (none at Adobe RGB).
        if sensor is not None:
            recipe['still_working'] = dict(recipe, matrix=sensor_matrix(film['colour_matrix']['coefficients']['q10'],
                                                                        sensor),
                                           chroma=body_chroma(film['chroma_matrix']['coefficients']['q10_builder_order']),
                                           **fit(curves, still_port))
            if any(not -4096 <= v <= 4095 for v in recipe['still_working']['matrix']):
                raise ValueError('Sensor-mapped coefficient cannot fit X70 signed parameter')
            del recipe['still_working']['gain_source']
        inputs = x100vi_inputs(image, engine, film)
        x100vi_profiles.append(dict(name=name, enum=enum(index), source_enum=X100VI_ENUMS[index],
                                    source_curve_ids=ids, x100vi=inputs, after_stage=after_stage(inputs),
                                    lost=lost_structure(film, curves, tone_fit, mono),
                                    source_matrix=film['colour_matrix']['coefficients']['q10'],
                                    source_chroma=film['chroma_matrix']['coefficients']['q10_builder_order'],
                                    base_gain_q10=hs_ratio[film_hs_rows[index]][HS_DR100_SLOT][3],
                                    **recipe))
    profiles = x100vi_profiles + [dict(name=NEUTRAL_NAME,
                                       enum=enum(len(x100vi_profiles)),
                                       source_slug='neutral', **neutral)]
    for recipe in sorted(profiles, key=lambda profile: profile['enum']):
        c.append('{' + ','.join(numbers(recipe[k]) if k != 'gain_source' else str(recipe[k]) for k in
                 ('matrix', 'chroma', 'bounds', 'corrections', 'gains', 'segments', 'gain_source', 'points')) + '},')
    c.append('};')
    # Still developments of the X100VI films (film_still_working 1) take their working-code recipe; the neutral
    # film keeps its sRGB one.
    keys = ('matrix', 'chroma', 'bounds', 'corrections', 'gains', 'segments', 'gain_source', 'points')
    c.append('const struct film_recipe film_still_recipes[FILM_COUNT] = {')
    for profile in sorted(profiles, key=lambda profile: profile['enum']):
        recipe = dict(profile['still_working'], gain_source=profile['gain_source']) if 'still_working' in profile else profile
        c.append('{' + ','.join(numbers(recipe[k]) if k != 'gain_source' else str(recipe[k]) for k in keys) + '},')
    c += ['};', 'const unsigned char film_still_working[FILM_COUNT] = ' +
          numbers([int('still_working' in profile) for profile in sorted(profiles, key=lambda p: p['enum'])]) + ';',
          'const unsigned char film_still_srgb_direct[FILM_COUNT] = ' +
          numbers([int('still_working' in profile and profile['name'] in STILL_SRGB_DIRECT)
                   for profile in sorted(profiles, key=lambda p: p['enum'])]) + ';']
    # Monochrome films have no luma-band preset; they get stock neutral
    # encoding. Sepia's code-constant tint is not part of a recipe.
    # Copy sources and icon names share an order independent of stored film values.
    added = [dict(slug=slug, value=profile['enum'], **{k: profile[k] for k in
                  ('matrix', 'chroma', 'bounds', 'corrections', 'gains', 'segments', 'points',
                   'gain_source')}) for slug, profile in zip(X100VI_SLUGS, x100vi_profiles)]
    added.append(dict(neutral, value=enum(len(X100VI_SLUGS))))
    sources = eterna_bleach_second(list(stock_sources) + [added[profile] for profile in ENUM_ORDER])
    # corrections are signed shorts; stock values keep their raw 11-bit pattern.
    source_rows = ['{' + ','.join('{'+','.join(str(v) for v in source[k])+'}' if k == 'corrections'
                                  else str(source[k]) if k == 'gain_source' else numbers(source[k])
                                  for k in ('matrix', 'chroma', 'bounds', 'corrections', 'gains',
                                            'segments', 'gain_source', 'points')) + '},'
                   for source in sources]
    c += ['const struct film_recipe film_sources[FILM_SOURCE_COUNT] = {', *source_rows, '};']
    c.append('const unsigned char film_source_values[FILM_SOURCE_COUNT] = ' +
             numbers([source['value'] for source in sources]) + ';')
    # Unloaded copies for walkthrough oracles, in their own translation unit so
    # the loaded tables' object is unchanged: film_sources and film_icon_names
    # are linked only where card films or the editor read them.
    oracle = ['#include "x70mod.h"', '#include "film_sims.h"',
              'const struct film_recipe film_walkthrough_sources[FILM_SOURCE_COUNT]'
              ' __attribute__((used, aligned(4), section(".x70mod.walkthrough_film_sources"))) = {',
              *source_rows, '};',
              # The stock film-sim icon ids and draw position the live_view
              # walkthrough checks, unloaded beside the icons.
              'const struct { unsigned int film[10]; unsigned short icon_x, icon_y; } '
              'film_walkthrough_indicator __attribute__((used, aligned(4), '
              'section(".x70mod.walkthrough_film_indicator"))) = { { '
              + ', '.join(f'{v:#x}u' for v in admission['film']) + ' }, '
              + f'{admission["icon"][0]}, {admission["icon"][1]} }};']
    guards = []
    assembly = ['#include "x70mod.h"', '.syntax unified', '.arm']
    # Every reference site is named: an X70 stock symbol (the mod source's
    # reference namespace, native_ui.source_index) plus a field offset, or an
    # instruction found by reading the named routine. The port binds each to
    # the target's located word (mod_port, mod_film.site_policy); values below
    # come from the selected target's located tables.
    ref, _ = source_index()
    # Target picker records are menu_tree record_bytes wide (X70 32, X-T1 20,
    # X20 16); column i pairs with reference column i, and reference columns
    # past the target width are roles the body lacks. A body narrower than the
    # bitmap column (X70 word 5) shows stock films by name in its shooting and
    # Fn lists, and its picker artwork is the Q picker's.
    record_width = record_words(stock)
    reference_width = record_words(selected_stock(REFERENCE))
    record_bytes, reference_bytes = 4*record_width, 4*reference_width
    bitmap_column = record_width > PICKER_BITMAP_WORD
    # Picker artwork, name and description: the first present table whose
    # reference record holds the name and description columns, and the film
    # bitmap where the body has that column (picker 1, else the shooting/Fn picker 5).
    carried = (REFERENCE_PICKER_NAME, REFERENCE_PICKER_DESCRIPTION) + ((REFERENCE_PICKER_BITMAP,) if bitmap_column else ())
    def reference_record(records):
        return list(struct.unpack(f'<{reference_width}I', fw.read(ref[records], reference_bytes)))
    description_table = next((index for index, (_, records, _) in enumerate(menus)
                              if set(carried) <= set(reference_record(records)[:record_width])), None)
    if description_table is None:
        raise StockInputError(f'{firmware_id}: no film picker carries the film name and description')
    description_records = menus[description_table][1]
    name_word, description_word = (reference_record(description_records).index(resource)
                                   for resource in (REFERENCE_PICKER_NAME, REFERENCE_PICKER_DESCRIPTION))
    node_fields = stock.fact('menu_tree')['descriptor']['fields']
    node_offsets = {NODE_CHILDREN: node_fields['item_array'], NODE_RECORDS: node_fields['handlers_pointer']}
    text_first = stock.fact('menu_supplementary_resources')['first_id']

    def target(name, size):
        """Bytes of the target table with one stock name."""
        return stock.read(stock.symbol(name), size)

    def words(data):
        return list(struct.unpack(f'<{len(data)//4}I', data))

    def resolver_ranges(ref):
        return source_index()[1][ref['ui_table_resolve_film_sim_18']]

    def code_slot(name):
        """A setting's word in ui_setting_code_tables, named by its slot symbol."""
        return data_site('ui_setting_code_tables', ref[name]-ref['ui_setting_code_tables'])

    def hook(site, expression, expected, *, data=True):
        """One word hook at a named reference site. `expected` is a named stock
        table (StockSite) or the reference word."""
        word = expected.address if isinstance(expected, StockSite) else expected
        if fw.u32(site.address) != word:
            raise ValueError(f'Stock word guard failed: {site.address:#x}')
        node = data and site.symbol.endswith('_node')
        offset = node_offsets[site.offset] if node else site.offset
        word_hook(fw,assembly,guards,'film',site,expression.replace('(unsigned int)','').strip(),expected,
                  target_offset=None if offset == site.offset else offset,
                  phase=('main' if node and site.offset == NODE_RECORDS else 'startup') if data else None)

    def array(name, rows):
        c.append(f'const unsigned int {name}[] = ' + numbers([v for row in rows for v in row]) + ';')

    def ram_array(name, rows, capacity):
        # Uncached (X70_SHARED): the card loader writes these on the timer
        # task while UI and image-processing code read them.
        values = [v for row in rows for v in row]
        if len(values) > capacity:
            raise ValueError(f'{name} exceeds its capacity')
        c.append(f'X70_SHARED unsigned int {name}[{capacity}] = ' + numbers(values) + ';')

    # The film setting's located conversion table at the body's native film
    # count and row width (X70 and X30 14 four-word rows; the 2013 bodies 13,
    # no CLASSIC CHROME, in three-word rows), extended with the added films at
    # their stable IDs.
    added_ids = [FIRST+i for i in range(PROFILE_COUNT)]
    data, native_count, row_words = code_table(stock, 'ui_film_conversion_slot')
    try:
        rows = extended_conversion(native_conversion_rows(firmware_id, data, native_count, row_words), row_words,
                                   FIRST, added_ids, USER_IDS)
    except StockInputError as error:
        raise StockInputError(f'{firmware_id}: {error}') from error
    array('film_conversion', rows)
    hook(code_slot('ui_film_conversion_slot'), '(unsigned int)film_conversion', data_site('ui_film_conversion'))
    # X70 points six slots (two per bracket mode) at one table; X30 has one
    # slot per mode, each with its own byte-identical table. Per-mode slots
    # expect the X70 table word; the port binds each to its slot's located
    # table (mod_film.site_policy).
    slots = bracket_slots(stock)
    brackets = range(len(slots))
    paired = BRACKET_LAYOUTS[len(slots)] == 'paired'
    tables = {code_table(stock, f'ui_film_bracket_{n}_conversion_slot') for n in brackets}
    if len(tables) != 1:
        raise StockInputError('Target film bracket conversion tables are absent or differ')
    (data, count, row_words), = tables
    array('film_bracket_conversion', extended_conversion(conversion_rows(data, count, row_words), row_words,
                                                         FIRST, added_ids, USER_IDS))
    for n in brackets:
        hook(code_slot(f'ui_film_bracket_{n}_conversion_slot'), '(unsigned int)film_bracket_conversion',
             data_site('ui_film_bracket_conversion') if paired else ref['ui_film_bracket_conversion'])

    # ui_setting_availability uses one-past-the-native-enum as its query of
    # the whole film setting. Move that sentinel and both constant callers;
    # otherwise ETERNA (14) takes the setting-level branch, bypassing the
    # per-choice compatibility/availability checks used by every picker.
    sentinel = FIRST + PROFILE_COUNT
    if sentinel > 0xff:
        raise ValueError('Availability sentinel exceeds the cmp/mov immediate')
    film_setting = (ref['ui_film_conversion_slot']-ref['ui_setting_code_tables'])//4
    native_films = selected_stock('x70-110').fact('menu_symbol_tables')['code'][str(film_setting)]['count']
    compare, queries = mod_film.reference_film_sites(fw.read, ref['ui_setting_availability'],
                                                     film_setting, native_films)
    hook(instruction_site(compare), hex(0xe3560000 | sentinel), fw.u32(compare), data=False)  # cmp r6, #sentinel
    for address in queries:
        hook(instruction_site(address), hex(0xe3a01000 | sentinel), fw.u32(address), data=False)  # mov r1, #sentinel

    # The shared settings resolver has two compatibility rows: other settings
    # fields (X70 three, X30 four) followed by ten selectable film codes.
    # Clone Classic Chrome's column, including its fallback under SRAUTO
    # and the restricted capture configuration. Unknown codes otherwise
    # bypass these rules. All three stock callers keep using this resolver.
    compatibility = compatibility_table(firmware_id)
    target_inputs = stock.inputs
    target_inputs.update(catalog_inputs)
    target_inputs.update(calibration_inputs())
    target_inputs[str(DESCRIPTIONS_PATH.relative_to(ROOT))] = sha(DESCRIPTIONS_PATH.read_bytes())
    target_inputs[str(TARGET_FILMS_PATH.relative_to(ROOT))] = sha(TARGET_FILMS_PATH.read_bytes())
    for slug in film_svg.SLUGS:
        for style in film_svg.SIZES:
            path = film_svg.path(slug, style)
            target_inputs[str(path.relative_to(ROOT))] = sha(path.read_bytes())
    target_inputs[str(CONVERSION_LAYOUTS_PATH.relative_to(ROOT))] = sha(CONVERSION_LAYOUTS_PATH.read_bytes())

    if compatibility is not None:
        keys = list(struct.unpack('<13I', fw.read(ref['ui_film_compatibility_keys'], 52)))
        if keys != [0, 0x1d, 0x18, 1, 3, 11, 12, 5, 7, 8, 9, 10, 13]:
            raise ValueError('Native compatibility key layout changed')
        target_keys, target_rules, inputs, _ = compatibility
        if sorted(target_keys[inputs:]) != sorted(keys[3:]) or target_keys[-1] != keys[-1]:
            raise ValueError('Target film compatibility choices changed')
        extra = list(range(FIRST, FIRST+PROFILE_COUNT)) + USER_IDS
        array('film_compatibility_keys', [target_keys+extra])
        array('film_compatibility_rules', [row+[row[-1]]*len(extra) for row in target_rules])
        columns = len(target_keys) + len(extra)
        if columns > 255:
            raise ValueError('Compatibility columns exceed the mov immediate')
        column_site = mod_film.reference_resolver_columns(fw.read, resolver_ranges(ref))
        hook(instruction_site(column_site), hex(0xe3a03000 | columns), fw.u32(column_site), data=False)  # mov r3, #columns

    for index, (table, slot) in enumerate(AVAILABILITY):
        # The stock reader steps the replacement table at the target's own value-record stride.
        rows, flags = availability_rows(stock, table)
        emitted = rows[:-1] + [[v]+flags for v in added_ids] + [[u]+flags for u in USER_IDS] + [rows[-1]]
        array(f'film_availability_{index}', emitted)
        hook(data_site(slot), f'(unsigned int)film_availability_{index}', data_site(table))

    # Keep native text positions/metrics independently for every record role.
    # Supplementary resources use inline 28-u16 strings + 10-byte dimensions.
    # Target records keep the reference field roles; each target text role
    # reuses the 10-byte metrics of its paired X70 role (X30 0x3b2..: equal
    # bytes to X70 0x3f3..).
    role_source = {}
    for _, records, _ in menus:
        for a, b in zip(words(fw.read(ref[records], reference_bytes)), words(target(records, record_bytes))):
            if (0 < a < 0xde0) != (0 < b < text_first) or (a >> 24 == 0xff) != (b >> 24 == 0xff):
                raise StockInputError('Target film record template differs in field roles')
            if 0 < b < text_first and role_source.setdefault(b, a) != a:
                raise StockInputError('Target film record role pairs two reference roles')
    # Every shared film's record repeats the reference column by column: a text
    # word has the reference word's English text, a bitmap word its payload.
    witness = reference_witness(firmware_id)
    for _, records, _ in menus:
        theirs = fw.read(ref[records], reference_bytes*len(CHOICES))
        source = {film: words(theirs[row*reference_bytes:(row+1)*reference_bytes]) for row, film in enumerate(CHOICES)}
        ours = target(records, record_bytes*len(choices))
        for row, value in enumerate(choices):
            for column, (b, a) in enumerate(zip(words(ours[row*record_bytes:(row+1)*record_bytes]),
                                                source[films[value]])):
                same = (a == b == 0 or
                        0 < b < text_first and 0 < a < 0xde0 and witness.same_text(b, a) or
                        b >> 24 == 0xff and a >> 24 == 0xff and witness.same_bitmap(b, a))
                if not same:
                    raise StockInputError(f'{firmware_id}: {records} word {column} of film value {value} '
                                          f'({b:#x}) is not the X70 word {a:#x}')
    roles = sorted(role_source)
    description_role, = [b for b, a in role_source.items() if a == REFERENCE_PICKER_DESCRIPTION]
    if len(descriptions) != len(X100VI_NAMES):
        raise ValueError('Unexpected X100VI description count')
    descriptions.append({'lines': []})
    resources = bytearray()
    resource_ids = {}
    for index, name in enumerate(NAMES):
        for role in roles:
            ident = TEXT_FIRST + len(resources)//66
            resource_ids[index, role] = ident
            # Description text has real native lines supplied by two narrow
            # resource thunks below; its inline slot supplies stock metrics.
            label = '' if role == description_role else LABELS[index]
            if len(label) > 27:
                raise ValueError('Supplementary string too long')
            # Native UI wide text is Fuji's 0xe100+byte encoding, as produced
            # by ov48b_encode_byte_text, rather than Unicode ASCII.
            resources += struct.pack(f'<{len(label)}H', *(0xe100+ord(ch) for ch in label)).ljust(56, b'\0')
            resources += fw.read(ref['ov48b_resource_dimensions']+role_source[role]*10, 10)
    # Card-loaded films: role-major blocks of USER_CAPACITY resources, so each
    # role (and the description role in particular) is one contiguous ID range.
    user_resource_first = TEXT_FIRST + len(resources)//66
    for role in roles:
        for slot in range(USER_CAPACITY):

            resources += bytes(56) + fw.read(ref['ov48b_resource_dimensions']+role_source[role]*10, 10)
    user_description_first = user_resource_first + roles.index(description_role)*USER_CAPACITY
    if sorted(DESCRIPTIONS) != sorted(X100VI_SLUGS + [NEUTRAL_SLUG]):
        raise ValueError('descriptions.json must describe every added film')
    for profile, description in enumerate(descriptions):
        # Retain untouched DAT extraction receipts alongside the displayed
        # mod captions, including original wording, line breaks and hashes.
        description['display_lines'] = DESCRIPTIONS[(X100VI_SLUGS + [NEUTRAL_SLUG])[profile]]
        if len(description['display_lines']) > 3:
            raise ValueError('Description exceeds native three-line panel')
        for line, text in enumerate(description['display_lines']):
            if not text or len(text) > DESCRIPTION_WIDTH or any(not 32 <= ord(ch) < 127 for ch in text):
                raise ValueError(f'Description line does not fit the panel: {text!r}')
            # Plain Unicode, as the stock language text: the stock text engine
            # draws it in the proportional help font. 0xe100+byte codes select
            # its narrow fixed-pitch glyphs instead (ov48b_encode_byte_text).
            c.append(f'const unsigned short film_description_{profile}_{line}[] = '+
                     numbers([ord(ch) for ch in text]+[0])+';')
    c.append('const struct film_description film_descriptions[FILM_COUNT] = {')

    for profile in ENUM_ORDER:
        description = descriptions[profile]
        ident = resource_ids[profile, description_role]
        description['resource'] = ident
        lines = [f'film_description_{profile}_{line}' for line in range(len(description['display_lines']))]
        c.append('{'+f'{ident},{len(lines)},'+'{'+','.join(lines+['0']*(3-len(lines)))+'}},')
    c.append('};')
    # Native bitmap helpers already route the last stock key (6fe) through a
    # separate 12-byte catalog. Preserve it and append the film artwork; the
    # large main catalog and all stock keys remain unchanged. Every added film
    # icon, and the restyled monochrome and PRO Neg. icons, compile from our
    # own SVG drawings (film_svg.py, icons/); no firmware artwork is read.
    drawn = film_svg.generate()
    def icon_of(slug, style, profile):
        width, height, blob = drawn[slug, style]
        return dict(style=style, profile=profile, width=width, height=height, blob=blob, size=len(blob),
                    sha256=sha(blob), source=str(film_svg.path(slug, style).relative_to(ROOT)))
    # Pickers for every profile, then Q bitmaps.
    icons = []
    for style in ('picker', 'q'):
        for profile, slug in enumerate(X100VI_SLUGS):
            icons.append(dict(icon_of(slug, style, profile), resource=BITMAP_FIRST+len(icons)))
    for slug in ['custom', 'new', NEUTRAL_SLUG, *ICON_ONLY_SLUGS]:
        for style in ('picker', 'q'):
            icons.append(dict(icon_of(slug, style, slug), resource=BITMAP_FIRST+len(icons)))
    neutral_icons = [next(i for i in icons if i['profile'] == NEUTRAL_SLUG and i['style'] == style)
                     for style in ('picker', 'q')]
    for icon in icons:
        icon['symbol'] = f"film_icon_{icon['style']}_{icon['profile']}".replace('-', '_')
    restyled = {(slug, style): drawn[slug, style] for slug in RESTYLED_SLUGS for style in ('picker', 'q')}
    restyled_symbols = {(slug, style): f'film_stock_{style}_{slug.replace("-", "_")}' for slug, style in restyled}
    # The icons share their container and most rings: the region keeps that
    # geometry and film_icons_build() writes each blob at FM_BootSettings.
    c += icon_geometry.render_c(icon_geometry.plan({
        'film_icon_group_catalog': [(icon['symbol'], icon['style'], icon['blob']) for icon in icons],
        'film_icon_group_stock': [(restyled_symbols[key], key[1], blob) for key, (_, _, blob) in restyled.items()]}),
        static_symbols=set(restyled_symbols.values()))
    contribute(out, NativeCatalogOwner.FILMS, resources, [
        {key: icon[key] for key in ('symbol', 'width', 'height')} for icon in icons],
        allocation_ids=dict(text_first=TEXT_FIRST, bitmap_first=BITMAP_FIRST))
    last_resource = TEXT_FIRST + len(resources)//66 - 1

    static_slugs = target_films(firmware_id, films.values())
    static_choices = len(static_slugs)
    choice_capacity = static_choices + USER_CAPACITY + 1
    c += ['#include "x70_walkthrough_native.h"', 'NATIVE_LAYOUT;']
    # Reuse the patched native graph, rather than maintaining a separate UI
    # occurrence list. Each setting's code supplies its stable symbolic name;
    # Fn and Q share the shooting film's canonical identity.
    native_names = {1: 'film_picker', 0x8a: 'film_fn_picker', 0xad: 'film_q_picker',
                    0x29: 'film_custom_picker'}
    native_names.update({0x22+i: f'film_bracket_{i+1}_picker' for i in range(3)})
    c.append('extern const unsigned int film_picker;')
    for _, _, nodes in menus:
        for node_name in nodes:
            node = ref[node_name]
            code, setting = fw.u32(node), fw.u32(node+8)
            name = native_names[code]
            canonical = 'film_picker' if code in (0x8a, 0xad) else name
            surface = 2 if code == 0xad else 4 if code == 0x8a else 1
            bracket = setting - (0x19d if setting < 0x1a0 else 0x1a0)
            observed = native_setting(firmware_id, node_name, bracket)
            node, setting, value_address, parent, key = (
                observed[field] for field in ('node','setting','value','parent','key'))
            c.append(f'NATIVE_SETTING({name}, {canonical}, {node:#x}, {setting:#x}, film_children, 0, '
                     f'{len(choices)}, 0, 0, 0, '
                     f'{value_address:#x}, {surface}, {parent:#x}, {key:#x});')
    enum_of = {STOCK_SLUGS[films[v]]: v for v in choices}
    enum_of.update({slug: enum(i) for i, slug in enumerate(X100VI_SLUGS)})
    enum_of[NEUTRAL_SLUG] = enum(len(X100VI_SLUGS))
    absent = set(STOCK_SLUGS.values()) - set(enum_of)
    if sorted(set(PICKER_ORDER) - absent) != sorted(enum_of) or len(set(PICKER_ORDER)) != len(PICKER_ORDER):
        raise ValueError('PICKER_ORDER must list every static film once')
    order = [enum_of[slug] for slug in static_slugs]
    # Until film_user_publish runs, the pickers list the stock films alone.
    # The walkthrough native-setting contract reads these static rows from
    # the image (mod_menu_native.inspect), so the list stays initialized; the
    # records are zero-filled until film_user_publish() fills them at
    # FM_BootSettings, before any task runs (film_user.c).
    stock_order = [v for v in order if v in choices]
    ram_array('film_children', [[v, 0] for v in stock_order] + [[END, 0]],
              2*choice_capacity)
    # Parent list values read word 0; the picker list keeps its name in word
    # 1 and its description/name roles in the remaining words. Identify the
    # shooting namespace from the checked native node, not a table ordinal.
    shooting_table, = [index for index, (_, _, nodes) in enumerate(menus)
                       if any(fw.u32(ref[node]) == 1 for node in nodes)]
    # The body's own picker icon of each stock film: the parent row draws the
    # target's artwork, not the reference's.
    stock_picker_icons = (words(target(description_records, len(choices) * record_bytes))[PICKER_BITMAP_WORD::record_width]
                          if bitmap_column else [0] * len(choices))
    parent_icons = list(stock_picker_icons) + [
        neutral_icons[0]['resource'] if profile == PROFILE_COUNT - 1 else icons[profile]['resource']
        for profile in range(PROFILE_COUNT)]
    templates = []
    static_records = []
    stock_value_by_enum = {}
    for index, (children, records, nodes) in enumerate(menus):
        if words(target(children, 8*len(choices)+8)) != [v for pair in
                [[v, 0] for v in choices] + [[END, 0]] for v in pair]:
            raise ValueError('Native film picker children changed')
        data = target(records, len(choices)*record_bytes)
        rows = [words(data[i*record_bytes:(i+1)*record_bytes]) for i in range(len(choices))]
        template = rows[0]
        reference = words(fw.read(ref[records], reference_bytes))
        bitmap = bitmap_column and reference[PICKER_BITMAP_WORD] == REFERENCE_PICKER_BITMAP
        for profile in range(PROFILE_COUNT):
            # A missing description needs a zero record resource as well as
            # the scene's plate gate; an empty resource is still present.
            row = [0 if v == description_role and not descriptions[profile]['display_lines'] else
                   resource_ids[profile, v] if 0<v<text_first else v for v in template]
            # Preserve each native picker layout: shooting/Fn use 36x36
            # artwork; Q uses its own original 80x48 bitmap resource.

            if not any(0<v<0xde0 for v in reference):
                row[0] = neutral_icons[1]['resource'] if profile == PROFILE_COUNT-1 else icons[len(X100VI_SLUGS)+profile]['resource']
            elif bitmap:
                row[PICKER_BITMAP_WORD] = neutral_icons[0]['resource'] if profile == PROFILE_COUNT-1 else icons[profile]['resource']
            rows.append(row)
        if index == shooting_table:
            stock_value_by_enum = {film: rows[row][0] for row, film in enumerate(choices)}
            if bitmap_column:
                parent_icon_records(rows, parent_icons)
        by_enum = dict(zip(choices + [enum(profile) for profile in range(PROFILE_COUNT)], rows))
        static_records.append([by_enum[v] for v in order])
        c.append(f'X70_SHARED unsigned int film_records_{index}[{record_width*choice_capacity}];')
        user = [ROLE_MARK | roles.index(v) if 0 < v < text_first else v for v in template]
        if not any(0 < v < 0xde0 for v in reference):
            user[0] = ICON_Q
        elif bitmap:
            user[PICKER_BITMAP_WORD] = ICON_PICKER
        if index == shooting_table and bitmap_column:
            user[0] = ICON_PICKER
        templates.append(user)
        for node in nodes:
            hook(data_site(node, NODE_CHILDREN), '(unsigned int)film_children', data_site(children))
            hook(data_site(node, NODE_RECORDS), f'(unsigned int)film_records_{index}', data_site(records))

    array('film_static_stock_value_resources',
          [[stock_value_by_enum.get(film, 0) for film in order]])
    c.append('unsigned int *const film_record_tables[FILM_MENU_COUNT] = {' +
             ','.join(f'film_records_{i}' for i in range(len(menus))) + '};')
    c.append(f'const unsigned int film_user_templates[FILM_MENU_COUNT][{record_width}] = {{' +
             ','.join(numbers(t) for t in templates) + '};')
    def icon_id(profile, style):
        return next(i['resource'] for i in icons if i['profile'] == profile and i['style'] == style)
    # icon= names and the built-in copy sources share these slugs.
    # Without a bitmap column a stock film has no picker artwork (0).
    picker_icons = (words(target(description_records, len(choices)*record_bytes))[PICKER_BITMAP_WORD::record_width]
                    if bitmap_column else [0]*len(choices))
    q_icons = words(target(Q_PICKER[1], len(choices)*record_bytes))[0::record_width]
    names = [(STOCK_SLUGS[films[v]], picker_icons[i], q_icons[i]) for i, v in enumerate(choices)]
    added = [(slug, icons[i]['resource'], icons[len(X100VI_SLUGS)+i]['resource'])
             for i, slug in enumerate(X100VI_SLUGS)]
    added.append((NEUTRAL_SLUG, neutral_icons[0]['resource'], neutral_icons[1]['resource']))
    names += [added[profile] for profile in ENUM_ORDER]
    names = eterna_bleach_second(names)
    source_names = list(names)
    # Icon-only names follow the copy sources: card films may use them for
    # icon=, never for base= (film_sources has FILM_SOURCE_COUNT entries).
    icon_only = [(slug, icon_id(slug, 'picker'), icon_id(slug, 'q')) for slug in ICON_ONLY_SLUGS]
    names += icon_only
    # FILM ICONS packs (icon-packs): every resource a pack redraws, by slug.
    pack_ids = {slug: (picker, q) for slug, picker, q in source_names}
    pack_ids.update({slug: (picker, q) for slug, picker, q in icon_only})
    pack_ids['custom'] = (icon_id('custom', 'picker'), icon_id('custom', 'q'))
    pack_ids['new'] = (icon_id('new', 'picker'), icon_id('new', 'q'))
    # A stock film the body lacks has no resource for a pack to redraw.
    if sorted(set(pack_ids) | absent) != sorted(icon_packs.SLUGS):
        raise ValueError('FILM ICONS slugs differ from the linked film artwork')
    c.append(f'const unsigned int film_icon_pack_ids[{len(icon_packs.SLUGS)}][2] = {{' +
             ','.join(f'{{{pack_ids.get(slug, (0, 0))[0]:#x},{pack_ids.get(slug, (0, 0))[1]:#x}}}'
                      for slug in icon_packs.SLUGS) + '};')
    if any(not ((0xff000000 < a < 0xff001000 or not bitmap_column and a == 0) and 0xff000000 < b < 0xff001000)
           for _, a, b in names):
        raise ValueError('Unexpected stock icon resource')
    c.append("struct film_stock_icon { unsigned int id; const unsigned char *blob; };")
    c.append('const struct film_stock_icon film_stock_icons[] = {' +
             ','.join(f'{{{ids[i]:#x},{restyled_symbols[slug, style]}}}'
                      for slug, style in restyled for ids in [pack_ids[slug]] for i in [style == 'q'] if ids[i])
             + ',{0,0}};')
    c.append('const unsigned int film_custom_icons[2] = {FILM_CUSTOM_ICON_PICKER, FILM_CUSTOM_ICON_Q};')
    c.append('const struct film_icon_name film_icon_names[FILM_ICON_NAMES] = {' +
             ','.join(f'{{"{n}",{a:#x},{b:#x}}}' for n, a, b in names) + '};')
    # Names inline, then the card-film artwork (film_custom_icons).
    oracle_names = [*names, ('custom', icon_id('custom', 'picker'), icon_id('custom', 'q'))]
    if any(len(n) >= WALKTHROUGH_NAME_BYTES for n, _, _ in oracle_names):
        raise ValueError('Film icon name does not fit the walkthrough record')
    oracle.append(f'const struct {{ char name[{WALKTHROUGH_NAME_BYTES}]; unsigned int picker, q; }} '
                  'film_walkthrough_icons[] __attribute__((used, aligned(4), '
                  'section(".x70mod.walkthrough_film_icons"))) = {' +
                  ','.join(f'{{"{n}",{a:#x},{b:#x}}}' for n, a, b in oracle_names) + '};')
    c.append('const unsigned int film_static_order[FILM_STATIC_CHOICES] = ' + numbers(order) + ';')
    c.append(f'const unsigned int film_static_records[FILM_MENU_COUNT][FILM_STATIC_CHOICES][{record_width}] = '+'{' + ','.join('{' + ','.join(numbers(row) for row in menu) + '}' for menu in static_records) + '}'+';')
    picker_icon = {slug: picker for slug, picker, _ in source_names}
    c.append('const unsigned int film_static_icons[FILM_STATIC_CHOICES] = ' +
             numbers([picker_icon[slug] for slug in static_slugs]) + ';')
    current = native_setting(firmware_id, 'ui_film_picker_5_alternate_node', 0)
    stock = selected_stock(firmware_id)
    # Only indicator.c needs these; a target lacking the accessor fails its build there.
    anchor_ids = ', '.join(f'{v:#x}u' for v in admission['anchor'])
    film_ids = ', '.join(f'{v:#x}u' for v in admission['film'])
    indicator = [f'#define FILM_INDICATOR_ANCHOR_IDS {{ {anchor_ids} }}',
                 f'#define FILM_INDICATOR_ANCHOR_COUNT {len(admission["anchor"])}',
                 f'#define FILM_INDICATOR_FILM_IDS {{ {film_ids} }}',
                 f'#define FILM_INDICATOR_FILM_COUNT {len(admission["film"])}',
                 f'#define FILM_INDICATOR_ICON_X {admission["icon"][0]}',
                 f'#define FILM_INDICATOR_ICON_Y {admission["icon"][1]}']
    plate = INFO_PLATES.get(firmware_id)
    if plate:
        x, y, width, height = plate['value']
        value_ids = ', '.join(f'{v:#x}u' for v in plate['values'])
        indicator += [f'#define FILM_INFO_PLATE_ID {plate["plate"]:#x}u',
                      f'#define FILM_INFO_VALUE_IDS {{ {value_ids} }}',
                      f'#define FILM_INFO_VALUE_COUNT {len(plate["values"])}',
                      f'#define FILM_INFO_VALUE_DX {x - plate["plate_at"][0]}',
                      f'#define FILM_INFO_VALUE_DY {y - plate["plate_at"][1]}',
                      f'#define FILM_INFO_VALUE_WIDTH {width}',
                      f'#define FILM_INFO_VALUE_HEIGHT {height}',
                      f'#define FILM_INFO_VALUE_ATTRIBUTE {plate["attribute"]:#x}u',
                      f'#define FILM_INFO_VALUE_INK {plate["ink"]:#x}u']
    special_count = int('ui_special_record_mode_setting_count' in stock.rows)
    # X70 keeps its description hook in film_descriptions.c.
    x70_target = int(firmware_id == 'x70-110')
    header = ['#ifndef FILM_GEN_H', '#define FILM_GEN_H', '/* Generated by generate.py. */',
              f'#define FILM_NATIVE_SETTING {current["setting"]:#x}u',
              f'#define FILM_NATIVE_VALUE_ADDRESS {current["value"]:#x}u',
              f'#define FILM_COUNT {len(NAMES)}',
              f'#define FILM_ACROS_FIRST {enum(X100VI_SLUGS.index("acros"))}', '#define FILM_ACROS_COUNT 4',
              f'#define FILM_USER_FIRST {USER_FIRST}', f'#define FILM_USER_LAST {USER_LAST}',
              f'#define FILM_USER_CAPACITY {USER_CAPACITY}',
              f'#define FILM_STATIC_CHOICES {static_choices}',
              f'#define FILM_AFTER_COLOR {sum(PICKER_ORDER.index(s) < PICKER_ORDER.index(NEUTRAL_SLUG) for s in static_slugs)}', f'#define FILM_STOCK_CHOICES {len(choices)}',
              f'#define FILM_CHOICE_CAPACITY {choice_capacity}',
              f'#define FILM_MENU_COUNT {len(menus)}', f'#define FILM_ROLE_COUNT {len(roles)}',
              f'#define FILM_SHOOTING_TABLE {shooting_table}',
              f'#define FILM_DESCRIPTION_TABLE {description_table}',
              f'#define FILM_RECORD_WORDS {record_width}',
              f'#define FILM_NAME_WORD {name_word}',
              f'#define FILM_DESCRIPTION_WORD {description_word}',
              f'#define FILM_DESCRIPTION_ROLE {roles.index(description_role)}',
              f'#define FILM_USER_RESOURCE_FIRST {user_resource_first:#x}',
              f'#define FILM_USER_DESCRIPTION_FIRST {user_description_first:#x}',
              f'#define FILM_ICON_NAMES {len(names)}',
              f'#define FILM_SOURCE_COUNT {len(sources)}',
              f'#define FILM_CUSTOM_ICON_PICKER {icon_id("custom", "picker"):#x}u',
              f'#define FILM_CUSTOM_ICON_Q {icon_id("custom", "q"):#x}u',
              f'#define FILM_NEW_ICON_PICKER {icon_id("new", "picker"):#x}u',
              f'#define FILM_NEW_ICON_Q {icon_id("new", "q"):#x}u',
              f'#define FILM_ROLE_MARK {ROLE_MARK:#x}u', f'#define FILM_ICON_PICKER_MARK {ICON_PICKER:#x}u',
              f'#define FILM_ICON_Q_MARK {ICON_Q:#x}u', f'#define FILM_CHOICE_END {END:#x}u',
              *indicator, f'#define FILM_SPECIAL_RECORD_MODE_COUNT {special_count}',
              f'#define FILM_TARGET_X70 {x70_target}',
              '/* X(first, count): native key/value intervals of the offered built-in films. */',
              '#define FILM_BUILTIN_RANGES(X) ' + ' '.join(f'X({first}, {count})' for first, count in builtin_ranges(static_slugs)),
              f'#define FILM_HIDDEN_MONOCHROME_AS_ACROS {int(firmware_id not in HIDDEN_MONOCHROME_STOCK)}',
              'struct film_icon_name { const char *name; unsigned int picker, q; };',
              'extern const struct film_icon_name film_icon_names[FILM_ICON_NAMES];',
              '/* Card-film artwork for icon=custom: picker, Q. */',
              'extern const unsigned int film_custom_icons[2];',
              '/* film_sources[i] is the recipe of film_icon_names[i] (same slug order). */',
              'extern unsigned int film_children[2*FILM_CHOICE_CAPACITY];',
              'extern unsigned int *const film_record_tables[FILM_MENU_COUNT];',
              'extern const unsigned int film_static_records[FILM_MENU_COUNT][FILM_STATIC_CHOICES][FILM_RECORD_WORDS];',
              f'extern const unsigned int film_user_templates[FILM_MENU_COUNT][{record_width}];',
              '#endif']
    (out/'film_gen.h').write_text('\n'.join(header)+'\n')
    def pointer(addr, register, symbol, expected_low, expected_high, condition=''):
        native_pointer(fw, assembly, guards, 'film', addr, register, symbol,
                       expected_low, expected_high, condition)

    if compatibility is not None:
        for table, symbol in (('ui_film_compatibility_keys', 'film_compatibility_keys'),
                              ('ui_film_compatibility_rules', 'film_compatibility_rules')):
            at, register = mod_film.reference_table_pointer(fw.read, resolver_ranges(ref), ref[table])
            pointer(at, register, symbol, fw.u32(at), fw.u32(at+4))
    # Only description IDs take the new branches. Every other resource
    # replays its verified first instruction and resumes the stock body.
    for entry, target, expected in [(ref['ov48b_resource_variants'], 'film_description_count', 0xe52db004),
                                    (ref['ov48b_catalog_text'], 'film_description_line', 0xe92d4818)]:
        symbol = target+'_thunk'
        if fw.u32(entry) != expected:
            raise ValueError('Description thunk instruction guard changed')
        assembly.extend([f'.section .text.{symbol},"ax"', f'.global {symbol}',
                         f'.type {symbol},%function', symbol+':'])
        for description in descriptions:
            assembly.extend([f"movw ip, #{description['resource']}", 'cmp r0, ip', f'beq {target}'])
        # Card-loaded films: one contiguous description range.
        assembly.extend([f'movw ip, #{user_description_first}', 'cmp r0, ip', f'blo {symbol}_stock',
                         f'movw ip, #{user_description_first+USER_CAPACITY-1}', 'cmp r0, ip', f'bls {target}',
                         f'{symbol}_stock:'])
        assembly.extend([f'.word 0x{expected:x}', f'b {instruction_site(entry).expression}+4', f'.size {symbol}, .-{symbol}',
                         f'fm_hook_insn {instruction_site(entry).expression}, {symbol}, 0x{expected:x}'])
        guards.append(dict(address=hex(entry), expected=hex(expected), value=symbol))
    if [n for n, _, _ in names][:len(sources)] != [src['slug'] for src in sources]:
        raise ValueError('Source and icon name orders differ')
    provenance = dict(x100vi_sha256=SOURCE_SHA256, x70_elf_sha256=sha(fw.bytes),
                      cfgdata_sha256=sha(cfg.data), sources=sources,
                      user_ids=[USER_FIRST, USER_LAST], user_capacity=USER_CAPACITY,
                      native_enum_range=[FIRST, FIRST+PROFILE_COUNT-1], resource_range=[TEXT_FIRST, last_resource],
                      picker_order=[dict(slug=slug, enum=enum_of[slug]) for slug in static_slugs],
                      catalog_firmware_id=firmware_id,
                      catalog_allocation=dict(text_first=TEXT_FIRST, bitmap_first=BITMAP_FIRST,
                                              text_capacity=TEXT_CAPACITY, bitmap_capacity=BITMAP_CAPACITY),
                      profiles=profiles, cross_camera=mapping.describe(),
                      still_layout=still_layout(firmware_id),
                      still_working_calibration=None if sensor is None else dict(
                          matrix='M_X100VI . S^-1, every film', sensor_s=[[round(v, 6) for v in row] for row in sensor],
                          sensor_basis='S [fitted, two-chart bridge] (sensor_relation.py: ColorChecker '
                                       'patches of raw files, X100VI to X-S20, X-S10 to the body\'s sensor)',
                          chroma='the X100VI 2 x 2 as stored, no scale'),
                      word_guards=guards,
                      # Reference picker nodes the target lacks, with the locator's reason.
                      **({'absent_pickers': absent_nodes} if absent_nodes else {}),
                      ui=dict(labels=LABELS,
                              icons=[{k:v for k,v in icon.items() if k!='blob'} for icon in icons],
                              film_icons=[{'slug': slug, 'picker': picker, 'q': q}
                                          for slug, picker, q in names],
                              descriptions=descriptions, language='English in all camera languages'),
                      calibration=dict(firmware=firmware_id, tone_curve=[v.tolist() for v in tone]),
                      scope='Exact X100VI 1.31 film inputs and the calibrated tone transfer. Stills follow still_layout '
                            '(working: the X100VI matrix on this sensor, M . S^-1, and its 2 x 2 as stored; RAW '
                            'CONVERSION is a still); live view and movie go through the cross-camera matrix mapping. Each profile lists what '
                            'this engine cannot hold (lost). No hardware validation.')
    (out/'film_tables.c').write_text('\n'.join(c)+'\n')
    (out/'film_walkthrough.c').write_text('\n'.join(oracle)+'\n')
    (out/'resource_pointers.S').write_text('\n'.join(assembly)+'\n')
    (out/'film-provenance.json').write_text(json.dumps(provenance, indent=2)+'\n')
    return target_inputs


if __name__ == '__main__':
    run_generator(generate)

"""X-S10 3.11: a recipe chosen in I.Q. > RECIPES sets the stock settings it names, each read back from the camera,
and leaves the settings the X-T3 5.11's ids name on the X-S10 as they were.

recipes/xp4/fields.c applies a recipe field by field through setp_apply_row(setting id, row): the ids are the
X-S10's own (lib/stock-settings/xp4/recipe-ids, from its menu_setting_names fact) and the row is the one of the body's conversion
table (setp_conv_tables) holding the recipe's value, for a film its Fujifilm film code. The guide applies one recipe
(CLASSIC Neg., DR200, DAYLIGHT with WB shift R+3 B-2, GRAIN EFFECT STRONG, COLOR CHROME EFFECT WEAK, COLOR +2,
HIGHLIGHT -1, SHADOW +1, SHARPNESS -1, HIGH ISO NR -2; every one off the stock defaults) with the mode dial at M (AUTO
greys most I.Q. rows, as in the noise-reduction X-S10 guide).

Not applied on the X-S10, so not in the recipe: Kelvin (recipe-ids/property_ids.json "skip": WB_KELVIN has no conversion
table), the film-sims added films and FX Blue and clarity (their mods are not built for the X-S10).

Before recipes had per-body ids, fields.c applied the X-T3's ids: 0x2fc (FILM SIMULATION there), 0x28e (WB), 0x30d
(DYNAMIC RANGE) and 0x31a (COLOR), which on the X-S10 are FUNCLOCK_DATE_TIME, FRAME_LINE_H_POS2_90, BUTTON_SETTING
and AEAF_LOCK_BUTTON. The guide reads the setting store around the apply and checks that their values did not
change (BUTTON_SETTING has no stored value on the X-S10: see HAZARD).

The recipe is applied on the Focal page's RECIPES picker through the paging guide's chooser steps (menu.py), and each
setting is read back twice: from the byte stock's store reader loads for it (STORED), which must be the c0 of the row
holding the recipe's value, and, on the rows whose Focal picker carries the stock picker's keys (FOCAL_ROWS), from the
key the picker opens on. GRAIN EFFECT is a page, TONE CURVE Focal's editor and WHITE BALANCE Focal's live WB
picker there, so those three are read from the store only, and the DAYLIGHT shift from the store."""
import json
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from decomp.mods.recipes.import_recipe import file_document
from decomp.mods.recipes.walkthroughs.keypad import menu as shared

FOLDER = 'FUJIMOD/RECIPES'
BASE = file_document({'v': 1, 'name': 'Readback base', 'film_simulation': 'Provia', 'dynamic_range': 'dr100',
        'white_balance': 'auto', 'white_balance_red': 0, 'white_balance_blue': 0,
        'highlight': 0, 'shadow': 0, 'color': 0, 'sharpness': 0, 'high_iso_nr': 0})
RECIPE = file_document({'v': 1, 'name': 'Readback', 'film_simulation': 'Classic Negative', 'dynamic_range': 'dr200',
          'white_balance': 'daylight', 'white_balance_red': 3, 'white_balance_blue': -2,
          'grain_roughness': 'strong', 'grain_size': 'small', 'color_chrome_effect': 'weak',
          'highlight': -1, 'shadow': 1, 'color': 2, 'sharpness': -1, 'high_iso_nr': -2})
FILES = {f'{FOLDER}/RBBASE.JSN': json.dumps(BASE).encode('ascii'),
         f'{FOLDER}/RBRECIPE.JSN': json.dumps(RECIPE).encode('ascii')}

NONE = 0x7ffffffe
# (caption, UI_SETP name, the conversion value fields.c applies for RECIPE): film code 0x11 CLASSIC Neg.; WB code 4
# DAYLIGHT; grain and color chrome 1 + OFF/WEAK/STRONG; tones and color x10; NR code 0x4000 for -2 (fields.c nr_code).
FIELDS = (
    ('FILM SIMULATION', 'UI_SETP_FILM_SIM', 0x11),
    ('DYNAMIC RANGE', 'UI_SETP_DRANGE', 200),
    ('WHITE BALANCE', 'UI_SETP_WB', 4),
    ('GRAIN EFFECT > ROUGHNESS', 'UI_SETP_GRAIN', 3),
    ('COLOR CHROME EFFECT', 'UI_SETP_SHADOWING', 2),
    ('TONE CURVE > HIGHLIGHT', 'UI_SETP_HIGHLIGHT', -10),
    ('TONE CURVE > SHADOW', 'UI_SETP_SHADOW', 10),
    ('COLOR', 'UI_SETP_STILLCOLOR', 20),
    ('SHARPNESS', 'UI_SETP_SHARPNESS', -10),
    ('HIGH ISO NR', 'UI_SETP_NR', 0x4000),
)
FILM_ROW = 15   # CLASSIC Neg. on the X-S10 3.11 (test_xp4_fields XS10_FILM_ROWS); the X-T3's row 15 is ETERNA

# The setting store the X-S10 3.11's stock getter reads (0x011316f0, reached from setp_effective_get 0x02107d54 with
# bank 0): its jump table (0x01131718, one entry per id) loads a setting from STORE + offset.
STORE, STORE_BYTES = 0x01b60504, 0x95f8
# Outside a custom setting (C1-C4) an entry loads one byte, the row's c0: FILM_SIM (entry 0x0113a014) +0x2e9 and
# DRANGE (0x0113a880) +0x2fc. A WB shift is kept per WB: setp_apply_row of WB_TUNING_R / _B (0x020ff48c, 0x020ff4f0)
# stores the row's c0 into the current WB's shift setting (0x0118d648, 0x0118d8dc), for DAYLIGHT (WB c0 3)
# WB_TUNING_R_CLEAR (0x01138a08) +0x2a7 and WB_TUNING_B_CLEAR (0x01138b08) +0x2a9, rows of WB_TUNING_R's / _B's table.
# The byte the reader loads per setting outside a custom setting: its jump-table entry (index id - 1) branches on
# r3 == 4 to `ldrb [STORE + offset]` (FILM_SIM 0x0113a030, DRANGE 0x0113a89c, WB 0x0113797c, GRAIN 0x0113b0a0,
# SHADOWING 0x0113afa0, HIGHLIGHT 0x0113ada0, SHADOW 0x0113aea0, STILLCOLOR 0x0113ab50, SHARPNESS 0x0113aca0,
# NR 0x01139824).
STORED = {'UI_SETP_FILM_SIM': 0x2e9, 'UI_SETP_DRANGE': 0x2fc, 'UI_SETP_WB': 0x289, 'UI_SETP_GRAIN': 0x30a,
          'UI_SETP_SHADOWING': 0x308, 'UI_SETP_HIGHLIGHT': 0x304, 'UI_SETP_SHADOW': 0x306,
          'UI_SETP_STILLCOLOR': 0x2ff, 'UI_SETP_SHARPNESS': 0x302, 'UI_SETP_NR': 0x2c3}
DAYLIGHT_SHIFT = {'UI_SETP_WB_TUNING_R_CLEAR': ('UI_SETP_WB_TUNING_R', 0x2a7, 'shift_red'),
                  'UI_SETP_WB_TUNING_B_CLEAR': ('UI_SETP_WB_TUNING_B', 0x2a9, 'shift_blue')}
# The ids whose getter entries those offsets come from.
STORE_IDS = {'UI_SETP_FILM_SIM': 0x446, 'UI_SETP_DRANGE': 0x45e, 'UI_SETP_WB_TUNING_R_CLEAR': 0x47f,
             'UI_SETP_WB_TUNING_B_CLEAR': 0x49d, 'UI_SETP_WB': 0x3c5, 'UI_SETP_GRAIN': 0xd3,
             'UI_SETP_SHADOWING': 0xd6, 'UI_SETP_HIGHLIGHT': 0x471, 'UI_SETP_SHADOW': 0x473,
             'UI_SETP_STILLCOLOR': 0x46b, 'UI_SETP_SHARPNESS': 0x46d, 'UI_SETP_NR': 0x3d3}
# The rows a Focal build lists with a picker whose choices carry the stock picker's keys (the conversion rows);
# film-sims' FILM SIMULATION picker keeps the stock films' keys and appends its own. WHITE BALANCE opens Focal's
# live WB picker, whose OK goes on to the shift grid, so it is read from the store only.
FOCAL_ROWS = ('FILM SIMULATION', 'DYNAMIC RANGE', 'COLOR CHROME EFFECT', 'COLOR', 'SHARPNESS', 'HIGH ISO NR')
IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
# The X-T3 5.11's FILM_SIM, WB, DRANGE and STILLCOLOR ids: (X-S10 name, store offset, bytes). 0x2fc (entry
# 0x01135dfc) ldrb +0x1eb, 0x28e (0x0113d854) ldrh +0xf2, 0x31a (0x01134924) ldrb +0x17e. 0x30d has no entry of its
# own in the getter's or the store's (0x010bd574) jump table: both fall to their id switch, which has no 0x30d case,
# so the getter answers 0 and setp_apply_row stores nothing for it.
HAZARD = {0x2fc: ('UI_SETP_FUNCLOCK_DATE_TIME', 0x1eb, 1), 0x28e: ('UI_SETP_FRAME_LINE_H_POS2_90', 0xf2, 2),
          0x30d: ('UI_SETP_BUTTON_SETTING', None, 0), 0x31a: ('UI_SETP_AEAF_LOCK_BUTTON', 0x17e, 1)}


def _conv(camera, setting):
    """(c0, c3) rows of the setting's conversion table, read from the firmware the camera runs."""
    pointer = camera.u32(camera.symbols['setp_conv_tables'] + 4 * setting)
    assert pointer, f'setting {setting:#x} has no conversion table'
    rows = []
    while len(rows) < 48:
        row = struct.unpack('<4I', camera.read(pointer + 16 * len(rows), 16))
        if row in ((0xffff,) * 4, (0xffffffff,) * 4):
            return rows
        rows.append((row[0], row[3]))
    raise AssertionError(f'setting {setting:#x}: no table terminator')


def _row_of(rows, value):
    """lib/recipe-codes: the first row whose c3 is the value."""
    found = [index for index, (_, c3) in enumerate(rows) if c3 != NONE and struct.unpack('<i', struct.pack('<I', c3))[0] == value]
    assert found, value
    return found[0]


def _setting_of(camera, table):
    """The setting a stock menu table edits: its header's property (menu_layout.table_header)."""
    offset = next(field['offset'] for field in camera.target['menu_layout']['table_header']['fields']
                  if field['name'] == 'property')
    return struct.unpack('<H', camera.read(table + offset, 2))[0]


def _children(camera, table):
    try:
        return [row['child'] for row in camera.menu_table(table)]
    except ValueError:
        return []


def _path(camera, page, setting):
    """The tables from the I.Q. page to the stock table editing `setting`: its row's child, or a column of its row's
    child (GRAIN EFFECT is ROUGHNESS and SIZE, TONE CURVE HIGHLIGHT and SHADOW, side by side on one screen)."""
    for child in _children(camera, page):
        if child and _setting_of(camera, child) == setting:
            return [child]
    found = [[child, grandchild] for child in _children(camera, page) if child
             for grandchild in _children(camera, child) if grandchild and _setting_of(camera, grandchild) == setting]
    assert len(found) == 1, (hex(setting), found)
    return found[0]


def _store(camera):
    return camera.read(STORE, STORE_BYTES)


def _stored(store, offset, size):
    return int.from_bytes(store[offset:offset + size], 'little')


def _hazard(store):
    return {setting: None if offset is None else _stored(store, offset, size)
            for setting, (_, offset, size) in HAZARD.items()}


def _shift(camera, store, table, offset):
    """The WB shift a stored byte holds: c3 of the row of `table`'s conversion table whose c0 it is."""
    raw = _stored(store, offset, 1)
    rows = [c3 for c0, c3 in _conv(camera, camera.setting_name(table)) if c0 == raw]
    assert len(rows) == 1, (table, raw)
    return struct.unpack('<i', struct.pack('<I', rows[0]))[0]


def _focal_apply_read(camera, guide, recipes, names, recipe):
    """Apply the recipe on the Focal page and read each setting back from the store and the stock pickers the page
    lists; returns (store after the apply, readback). Two recipes list on one page, so a recipe's choice slot is its
    catalog index (menu.py page_rows)."""
    from emulator.viewer.xs10_311 import focal_nav as nav
    nav.open_page(camera)
    tab = nav.tab_index(camera, IMAGE_QUALITY)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)
    nav.goto_row(camera, 'RECIPES')
    with guide.step('Open I.Q. > RECIPES'):
        assert shared._open(camera, recipes, names) == 0
    if nav.state(camera).picker_current == recipe:     # OK on the held choice applies nothing: apply the other first
        shared._apply(camera, guide, recipes, names, 1 - recipe, 1 - recipe)
        shared._open(camera, recipes, names)
    shared._apply(camera, guide, recipes, names, recipe, recipe)
    after = _store(camera)

    readback = {}
    for caption, name, value in FIELDS:
        setting = camera.setting_name(name)
        rows = _conv(camera, setting)
        expected = _row_of(rows, value)
        entry = readback[caption] = dict(setting=hex(setting), value=value, row=expected,
                                         stored=_stored(after, STORED[name], 1))
        if caption in FOCAL_ROWS:
            with guide.step(f'Open I.Q. > {caption}'):
                nav.open_picker(camera, caption)
                entry.update(item=nav.picker_item(camera), highlighted=nav.state(camera).choice_key)
                assert nav.state(camera).choice == nav.state(camera).picker_current, (caption, entry)
            with guide.step('Back to the I.Q. list'):
                camera.press('back', until=lambda: nav.state(camera).picker == 0,
                             description=f'the {caption} picker to close')
        with guide.step(f'{caption} holds the recipe\'s value'):
            assert entry['stored'] == rows[expected][0] & 0xff, (caption, entry, rows[expected])
            if caption in FOCAL_ROWS:       # the page's choices carry the stock picker's keys, the conversion rows
                assert entry['highlighted'] == expected, (caption, entry)
    assert readback['FILM SIMULATION']['highlighted'] == FILM_ROW, readback['FILM SIMULATION']
    nav.close_page(camera)
    assert camera.focal_health().error == 0
    return after, readback


@card_files(FILES)
@walkthrough('Apply a recipe on the X-S10 and read its settings back', role='test')
def apply_readback(camera, guide):
    if camera.control_position('mode_dial') != 'M':
        camera.set_mode_dial('M')   # AUTO greys most I.Q. rows (DYNAMIC RANGE, TONE CURVE, ...) and keeps their values
    recipes = shared.Recipes(camera)
    names = recipes.names()
    assert sorted(names) == sorted(recipe['name'].upper() for recipe in (BASE, RECIPE)), names  # chooser.c captions
    recipe = names.index(RECIPE['name'].upper())
    assert {name: camera.setting_name(name) for name in STORE_IDS} == STORE_IDS
    before = _store(camera)

    assert getattr(camera, 'focalized_ui_menu', None) is not None, 'this guide needs a build with Focalized UI'
    after, readback = _focal_apply_read(camera, guide, recipes, names, recipe)

    store = _store(camera)
    shift = {name: _shift(camera, store, table, offset) for name, (table, offset, _) in DAYLIGHT_SHIFT.items()}
    guide.report['readback'] = dict(readback, wb_shift=shift)
    with guide.step('DAYLIGHT\'s WB shift is R+3 B-2'):
        assert shift == {name: RECIPE['white_balance'][field] for name, (_, _, field) in DAYLIGHT_SHIFT.items()}, shift

    old, new = _hazard(before), _hazard(after)
    changed = sorted(offset for offset in range(STORE_BYTES) if before[offset] != after[offset])
    guide.report['xt3_ids'] = {hex(setting): dict(name=HAZARD[setting][0], before=old[setting], after=new[setting])
                               for setting in HAZARD}
    guide.report['store_changed'] = [hex(offset) for offset in changed]
    with guide.step('The settings the X-T3 ids name on the X-S10 are unchanged'):
        for setting, (name, offset, size) in HAZARD.items():
            assert camera.setting_name(name) == setting, (name, setting)
            if offset is not None:
                assert not set(range(offset, offset + size)) & set(changed), (name, old[setting], new[setting])
        assert old == new, (old, new)

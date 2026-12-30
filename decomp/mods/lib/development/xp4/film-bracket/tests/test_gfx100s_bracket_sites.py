"""GFX100S 2.13 facts relied on by bracket.c, grouped_name.c, gfx100s-213/bracket_hooks.S,
and custom-settings-bkt/xpp/menu.c. No build and no firmware execution: instructions,
menu tables, and conversion tables are verified directly against GXUP0004.DAT."""
import json
import re
import struct
from pathlib import Path

import pytest
from tools import firmware_registry, stock_facts

ROOT = Path(__file__).resolve().parents[7]
MODS = Path(__file__).resolve().parents[5]
FIRMWARE = 'gfx100s-213'
STOCK = json.loads((MODS / 'stock' / f'{FIRMWARE}.generated.json').read_text())
FACTS = json.loads(stock_facts.firmware_file(firmware_registry.load('gfx100s-213'), 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
SYMBOLS = {name: int(value, 16) for name, value in STOCK['targets'][FIRMWARE]['symbols']['addresses'].items()}
for name, row in FACTS.items():
    SYMBOLS.setdefault(name, int(row['address']))
HEADER = (MODS / 'targets' / f'{FIRMWARE}.h').read_text()
HOOKS = (Path(__file__).resolve().parents[1] / FIRMWARE / 'bracket_hooks.S').read_text()
END = 0xffff
HOLE = 0x7ffffffe


def _define(name):
    value = re.search(rf'^#define {name} (\(-?\d+\)|0x[0-9a-f]+|\d+)u?$', HEADER, re.M)
    assert value, name
    return int(value.group(1).strip('()'), 0)


def _fields():
    body = re.search(r'#define XPP_BKT_FIELDS\(X\) \\\n((?:.*\\\n)*.*\n)', HEADER).group(1)
    return [(int(p.rstrip('u'), 0), int(o.rstrip('u'), 0))
            for p, o in re.findall(r'X\((0x[0-9a-fA-F]+u?),\s*(0x[0-9a-fA-F]+u?)\)', body)]


def _page_rows():
    body = re.search(r'#define XPP_BKT_PAGE_ROWS\(X\) \\\n((?:.*\\\n)*.*\n)', HEADER).group(1)
    film_key = _define('XPP_BKT_FILM_ROW_KEY')
    out = []
    for k, sym in re.findall(r'X\(([^,]+),\s*(\w+)\)', body):
        key = film_key if k.strip() == 'XPP_BKT_FILM_ROW_KEY' else int(k.strip().rstrip('u'), 0)
        out.append((key, sym))
    return out


@pytest.fixture(scope='module')
def read():
    from decomp.mods.lib.films.xt3 import curve_registry
    try:
        reader = curve_registry.firmware_reader(FIRMWARE)
        reader(SYMBOLS['bkt_select_table'], 4)
    except Exception as error:  # firmware not materialized
        pytest.skip(str(error))
    return reader


def _word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def _rows(read, prop):
    table = _word(read, SYMBOLS['setp_conv_tables'] + 4 * prop)
    assert table, f'{prop:#x}: null conversion table'
    rows = []
    for index in range(64):
        row = struct.unpack('<4i', read(table + 16 * index, 16))
        if row[0] == END:
            return rows
        rows.append(row)
    raise AssertionError(f'{prop:#x}: no end row')


def test_all_eleven_instruction_hooks_match_stock(read):
    hooks = re.findall(r'fm_hook_insn\s+(\w+),\s*(\w+),\s*(0x[0-9a-fA-F]+)', HOOKS)
    assert len(hooks) == 11
    for symbol, _, expected_hex in hooks:
        site = SYMBOLS[symbol]
        expected = int(expected_hex, 16)
        assert _word(read, site) == expected, f'{symbol} @ {site:#x}'


def test_all_five_bl_hooks_match_stock(read):
    bl_pairs = [
        ('reccf_bkt_free_slots_call', 'reccf_free_still_slots'),
        ('reccf_clone_call_1', 'reccf_clone_frame'),
        ('reccf_clone_call_2', 'reccf_clone_frame'),
        ('reccf_media_write_call', 'reccf_media_write'),
        ('reccf_dcf_alloc_call', 'reccf_dcf_alloc_name'),
    ]
    for site_sym, target_sym in bl_pairs:
        site, target = SYMBOLS[site_sym], SYMBOLS[target_sym]
        imm24 = ((target - (site + 8)) >> 2) & 0xffffff
        assert _word(read, site) == (0xeb000000 | imm24), f'{site_sym} -> {target_sym}'


def test_drv_bkt_select_table_and_property(read):
    tbl = SYMBOLS['bkt_select_table']
    prop = struct.unpack('<H', read(tbl + 4, 2))[0]
    assert prop == _define('XPP_SETP_BKT_SELECT') == 0x609
    assert _word(read, tbl + 0x14) == SYMBOLS['bkt_select_rows']
    assert _word(read, tbl + 0x18) == SYMBOLS['bkt_select_resources']

    keys = []
    for i in range(16):
        k, child = struct.unpack('<2I', read(SYMBOLS['bkt_select_rows'] + 8 * i, 8))
        if k == HOLE:
            break
        assert child == 0
        keys.append(k)
    assert keys == [0, 1, 2, 3]
    assert _define('XPP_BKT_CUSTOM_SETTINGS_CHOICE') not in keys

    # Key 1 (FILM SIMULATION BKT) maps to drive 6 in setp_conv_tables[0x609] column 2.
    conv = _rows(read, prop)
    assert conv[_define('XPP_BKT_FILM_CHOICE')][2] == _define('XPP_BKT_FILM_DRIVE') == 6


def test_shooting_setting_bkt_page_rows_match_stock(read):
    tbl = SYMBOLS['bkt1_setting_table']
    assert _word(read, tbl + 0x14) == SYMBOLS['bkt1_setting_rows']
    assert _word(read, tbl + 0x18) == SYMBOLS['bkt1_setting_resources']

    expected_rows = _page_rows()
    assert len(expected_rows) == 15
    for i, (exp_key, exp_sym) in enumerate(expected_rows):
        k, child = struct.unpack('<2I', read(SYMBOLS['bkt1_setting_rows'] + 8 * i, 8))
        assert (k, child) == (exp_key, SYMBOLS[exp_sym]), f'row {i}: {exp_sym}'
    end_key, _ = struct.unpack('<2I', read(SYMBOLS['bkt1_setting_rows'] + 8 * len(expected_rows), 8))
    assert end_key == HOLE


def test_all_iq_wb_and_signed_conversion_tables(read):
    for prop, _ in _fields():
        assert _rows(read, prop), hex(prop)
    for prop in (_define('XPP_BKT_FILM_PROPERTY'), _define('XPP_BKT_PROP_RAW_MODE'),
                 _define('XPP_BKT_PROP_WB_MODE'), _define('XPP_BKT_PROP_WB_SHIFT_R_CONV'),
                 _define('XPP_BKT_PROP_WB_SHIFT_B_CONV')):
        assert _rows(read, prop), hex(prop)
    # Signed ranges verified: CLARITY (-5..+5), MONO_WC/MG (-18..+18)
    clarity_c2 = [r[2] for r in _rows(read, 0x03e7) if r[2] != HOLE]
    assert min(clarity_c2) == -5 and max(clarity_c2) == 5
    for mono_prop in (0x0465, 0x0467):
        vals = [r[2] for r in _rows(read, mono_prop) if r[2] != HOLE]
        assert min(vals) == -18 and max(vals) == 18


def test_gfx100s_menu_capacity_and_slot_macros(read):
    assert _define('XPP_MENU_IQ_PAGE_TABLES') == 1
    assert _define('XPP_REC_PAGE_INDEX') == 0x80
    assert _define('XPP_MENU_PAGES_MAX') >= 10
    assert _define('XPP_MENU_VALUE_POOL') >= 152
    assert _define('XPP_BKT_MAX_LATER') == 5
    assert _define('XPP_BKT_CUSTOM_SLOTS') == 6
    assert _define('XPP_BKT_MEDIA_CTX_TO_PARAM_OFF') == 0x1c
    assert _define('XPP_BKT_DCF_DST_FOLDER_NAME_OFF') == 0x50
    assert _define('XPP_BKT_DCF_DST_FOLDER_NUM_OFF') == 0x6c
    assert _define('XPP_BKT_DCF_DST_FILE_NUM_OFF') == 0x6e
    # Verify GFX100S REC sub-page template table 0x017dbed4 (idx 0x80, kind 8, prop 9, rpp 8).
    idx, kind, flags, prop, _res, rpp = struct.unpack_from('<HBBHHI', read(0x017dbed4, 12))
    assert (idx, kind, flags, prop, rpp) == (0x80, 8, 0, 9, 8)
    menu_c = (MODS / 'custom-settings-bkt/xpp/menu.c').read_text()
    assert '#if FM_BKT_LATER_SLOTS' not in menu_c
    for slot in (3, 4, 5):
        assert f'#if XPP_BKT_MAX_LATER >= {slot}' in menu_c

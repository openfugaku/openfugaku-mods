"""X-T3 5.11 emulator coverage for the Focalized UI stock menu model (lib focal/xpp-menu-model).

One cold boot to REC with the focal-xt3-menu-probe mod; MENU/OK makes the probe enumerate the
model once from the live stock tables. The test checks the eight tabs, their row counts against
the stock tables read from emulator memory, and known English labels, and dumps the whole
tab/row/label/value list to out/xt3_menu_model/ (or $XT3_MENU_MODEL_OUT) as menu_model.json.
"""
import json
import os
import struct
import tempfile
from functools import cache
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_MENU_MODEL_OUT', ROOT / 'out' / 'xt3_menu_model'))
TABS, MAX_ROWS, LABEL = 8, 40, 48
FIRST_TAB_KEY = 0x49
TAB_NAMES = ['I.Q.', 'AF/MF', 'SHOOTING', 'FLASH', 'MOVIE', 'SET UP', 'MY MENU', 'PLAYBACK']
HEADER = struct.Struct('<5I')
PLAYBACK_KEY = 0x50
KEY_LIST, KEY_LIST_STRIDE = 0x135f3f8, 8

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000),
              pytest.mark.timeout(3000)]


def text(raw):
    return raw.split(b'\0', 1)[0].decode('utf-8')


def read_probe(camera):
    address = camera.mod_address('FocalXt3Menu_probe')
    size = HEADER.size + 4 * 2 * TABS + TABS * LABEL + 4 * TABS * MAX_ROWS + TABS * MAX_ROWS \
        + 2 * TABS * MAX_ROWS * LABEL
    data = camera.read(address, size)
    registered, runs, ready, error, tabs = HEADER.unpack_from(data)
    at = HEADER.size
    keys = struct.unpack_from(f'<{TABS}I', data, at); at += 4 * TABS
    rows = struct.unpack_from(f'<{TABS}I', data, at); at += 4 * TABS
    titles = [text(data[at + i * LABEL:at + (i + 1) * LABEL]) for i in range(TABS)]; at += TABS * LABEL
    properties = struct.unpack_from(f'<{TABS * MAX_ROWS}I', data, at); at += 4 * TABS * MAX_ROWS
    opens = data[at:at + TABS * MAX_ROWS]; at += TABS * MAX_ROWS
    labels = data[at:at + TABS * MAX_ROWS * LABEL]; at += TABS * MAX_ROWS * LABEL
    values = data[at:at + TABS * MAX_ROWS * LABEL]
    tab_list = []
    for tab in range(min(tabs, TABS)):
        entries = []
        for row in range(min(rows[tab], MAX_ROWS)):
            index = tab * MAX_ROWS + row
            span = slice(index * LABEL, (index + 1) * LABEL)
            entries.append(dict(row=row, label=text(labels[span]), value=text(values[span]),
                                property=properties[index], opens=bool(opens[index])))
        tab_list.append(dict(tab=tab, name=TAB_NAMES[keys[tab] - FIRST_TAB_KEY] if keys[tab] else '',
                             key=keys[tab], title=titles[tab],
                             rows=rows[tab], entries=entries))
    return dict(registered=registered, runs=runs, ready=ready, error=error, tabs=tabs, tab_list=tab_list)


def boot_probe():
    """A cold boot to REC of the probe mod's SD card; MENU/OK makes it read the menu once."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-menu-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', ['fujimod', 'focal-xt3-menu-probe'], mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


def read_menu(camera):
    """Press MENU/OK over REC and return the menu the probe read."""
    camera.press('menu_ok', until=lambda: read_probe(camera)['ready'] == 1,
                 description='the menu model to be read')
    return read_probe(camera)


@cache
def stock_tabs():
    """The stock REC menu's tabs and rows, read from this firmware once per test process."""
    probe = read_menu(boot_probe())
    assert probe['registered'] == 1 and probe['error'] == 0 and probe['tabs'], probe
    return probe['tab_list']


def read_tab_rows(camera):
    """The REC tab table's rows: the item, the tab table key each opens and what menucom_request
    answers for it."""
    data = camera.read(camera.mod_address('FocalXt3TabRows_probe'), 4 * (1 + 3 * TABS))
    words = struct.unpack(f'<{1 + 3 * TABS}I', data)
    count = words[0]
    return [dict(item=words[1 + n], key=words[1 + TABS + n], answer=words[1 + 2 * TABS + n])
            for n in range(count)]


def stock_row_count(camera, key):
    """The row count of a stock table found through the key list (u16 key, pad, table pointer)."""
    for index in range(512):
        entry, table = struct.unpack('<HxxI', camera.read(KEY_LIST + KEY_LIST_STRIDE * index, 8))
        if table == 0:
            break
        if entry == key:
            return len(camera.menu_table(table))
    raise AssertionError(f'no stock table for key {key:#x}')


@pytest.fixture(scope='module')
def camera():
    return boot_probe()


def test_xt3_menu_model_enumerates_stock_menu(camera):
    before = read_probe(camera)
    assert before['registered'] == 1 and before['error'] == 0, before
    probe = read_menu(camera)
    (OUT / 'menu_model.json').write_text(json.dumps(probe, indent=1, ensure_ascii=False))
    print('MENU_MODEL_DUMP', OUT / 'menu_model.json')
    assert probe['error'] == 0 and 0 < probe['tabs'] <= TABS, probe
    tabs = probe['tab_list']
    tab_rows = read_tab_rows(camera)
    probe['tab_rows'] = tab_rows
    (OUT / 'menu_model.json').write_text(json.dumps(probe, indent=1, ensure_ascii=False))
    # The REC menu lists the stock REC tab table's available tabs: no PLAYBACK MENU (a row of the
    # playback tab table) and no tab still empty (MY MENU with no items).
    assert [t['name'] for t in tabs] == ['I.Q.', 'AF/MF', 'SHOOTING', 'FLASH', 'MOVIE', 'SET UP'], probe
    # The stock answers behind that: MY MENU (no items) is disabled, SET UP answers 3, shown.
    assert {row['key']: row['answer'] for row in tab_rows} == \
        {0x49: 0, 0x4a: 0, 0x4b: 0, 0x4c: 0, 0x4d: 0, 0x4e: 3, 0x4f: 2}, tab_rows
    assert PLAYBACK_KEY not in [t['key'] for t in tabs]
    assert all(t['title'] for t in tabs), tabs
    for tab in tabs:
        assert tab['rows'] > 0, tab
        assert tab['rows'] <= MAX_ROWS, tab
        assert tab['rows'] == stock_row_count(camera, tab['key']), tab
        assert all(entry['label'] for entry in tab['entries']), tab
    labels = {t['name']: [e['label'] for e in t['entries']] for t in tabs}
    assert 'IMAGE SIZE' in labels['I.Q.'], labels['I.Q.']
    assert 'USER SETTING' in labels['SET UP'], labels['SET UP']
    assert 'FLASH FUNCTION SETTING' in labels['FLASH'], labels['FLASH']
    # A table that only groups rows has no property and no value.
    sets = {e['label']: e for e in tabs[5]['entries']}
    assert sets['USER SETTING']['property'] == 0 and sets['USER SETTING']['value'] == ''
    iq = {e['label']: e for e in tabs[0]['entries']}
    assert iq['IMAGE QUALITY']['value'] == 'FINE' and iq['IMAGE QUALITY']['property'] == 730

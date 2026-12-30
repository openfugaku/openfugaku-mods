"""The X-T4 2.12's body data (../bodies/xt4-212.json) against the captured menu tree and the image.

generate.py itself refuses a row, section or list whose captured labels lead nowhere. The movie position's
settings are named by number, since the probe captured the still position alone; the image test finds each
of them below its movie tab.
"""
import json
from pathlib import Path
import struct
import subprocess
import sys

import pytest

from tools import firmware_registry as registry

HERE = Path(__file__).resolve().parents[1]
ROOT = HERE.parents[4]
FIRMWARE = 'xt4-212'
MOVIE_TABS = (0x5e, 0x5f, 0x60, 0x61, 0x62)
MAX_ROOTS, MAX_ROWS, MAX_DEPTH = 4096, 1024, 6
# struct menu_table (lib/menu/xpp-layout): the property's u16 and the rows' address, and the row-end key.
PROPERTY, ROWS, ROW_END = 4, 0x14, 0x7ffffffe


@pytest.fixture(scope='module')
def target():
    return json.loads((ROOT / f'decomp/mods/targets/{FIRMWARE}.json').read_text())


@pytest.fixture(scope='module')
def body():
    return json.loads((HERE / f'bodies/{FIRMWARE}.json').read_text())


@pytest.fixture(scope='module')
def header(tmp_path_factory):
    out = tmp_path_factory.mktemp('stock-menu')
    document = out / 'target.json'
    document.write_text(json.dumps(dict(firmware=FIRMWARE,
                                        firmware_sha256=registry.load(FIRMWARE)['source']['sha256'])))
    subprocess.run([sys.executable, str(HERE / 'generate.py'), '--out', str(out), '--target', str(document),
                    '--inputs', str(out / 'inputs.json')], check=True)
    lines = (out / 'fm_stock_menu_facts.h').read_text().splitlines()
    return dict(line.split(' ', 2)[1:] for line in lines if line.startswith('#define ') and line.count(' ') > 1)


def test_the_movie_position_has_its_own_tabs(header, body, target):
    """Stock's REC entry lists the tabs from 0x5e while INPUT's record mode is the movie one."""
    assert int(header['FM_STOCK_MENU_MOVIE_TAB'].rstrip('u'), 0) == MOVIE_TABS[0]
    assert int(header['FM_STOCK_MENU_MOVIE_MODE'].rstrip('u'), 0) == 0x2d
    assert target['defines']['FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY'] == '0x5e'
    assert target['defines']['FOCAL_XT3_RECORD_MODE_MOVIE'] == '0x2d'
    assert [int(s['tab_key'], 0) for s in body['sections'] if 'tab_key' in s] == list(MOVIE_TABS)


@pytest.fixture(scope='module')
def image(target):
    from tools.bringup.locators.firmware_image import FirmwareImage
    try:
        found = FirmwareImage(FIRMWARE)
        found.read(int(target['menu_layout']['key_list']['address'], 0), 4)
    except (OSError, ValueError, KeyError) as error:
        pytest.skip(f'{FIRMWARE} firmware image unavailable: {error}')
    return found


@pytest.fixture(scope='module')
def tables(image, target):
    """{property: {movie tab, ...}} of the tables below the movie tabs, by lib/menu/xpp-layout's header."""
    word = lambda address: struct.unpack('<I', image.read(address, 4))[0]
    layout, roots, below = target['menu_layout'], {}, {}
    address = int(layout['key_list']['address'], 0)
    for _ in range(MAX_ROOTS):
        table = word(address + 4)
        if not table:
            break
        roots[word(address) & 0xffff] = table
        address += 8

    def walk(table, tab, depth):
        rows = word(table + ROWS)
        if not rows or depth > MAX_DEPTH:
            return
        below.setdefault(word(table + PROPERTY) & 0xffff, set()).add(tab)
        for at in range(MAX_ROWS):
            key, child = word(rows + 8 * at), word(rows + 8 * at + 4)
            if key == ROW_END:
                return
            if child:
                walk(child, tab, depth + 1)
    for tab in MOVIE_TABS:
        walk(roots[tab], tab, 0)
    return below


def test_the_movie_settings_named_by_number_are_the_movie_tabs_own(tables, body):
    named = [item for name in ('row_choice_lists', 'shift_grids', 'stock_lists', 'movie_lists') for item in body[name]
             if 'setting' in item]
    assert named
    for item in named:
        assert int(item['property'], 0) in tables, item
    grid = next(item for item in body['shift_grids'] if 'setting' in item)
    assert tables[int(grid['property'], 0)] == {0x5f}

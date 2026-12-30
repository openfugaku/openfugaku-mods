"""lib/menu's X-T20 stock lists (menu_entries.c): checks of the generated header and the C source.

The engine restates the stock rows of the three lists an item's parent can name (SAVE
DATA SET-UP, the REC menu's I.Q. page, the SET-UP section list), because the boot table
walk reads them before library code runs. Each restated list must equal the firmware's,
row for row, and end there until the engine appends its rows; the list's table words
point at the restated rows and the library's resources, replacing the stock arrays.

The restated rows are the xpp-layout generator's row lists, which menu_entries.c places
before the end row; no mod build is needed to read them."""
import importlib.util
import json
import re
import struct

import pytest

from tools import firmware_registry as registry
from tools.sd_boot import xpp_mods

FIRMWARE = 'xt20-211'
TARGET = registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json'
ENTRIES = registry.ROOT / 'decomp/mods/lib/menu/xpp/menu_entries.c'
GENERATOR = registry.ROOT / 'decomp/mods/lib/menu/xpp-layout/generate.py'

# list macro, list table, its stock rows array, its stock resources, the library's rows
LISTS = [
    ('SETUP_SAVE', 'setup_save_table', 'setup_save_rows', 'setup_save_resources', 'xpp_menu_entries_setup_rows'),
    ('IMAGE', 'recmenu_image_table', 'recmenu_image_rows', 'recmenu_image_resources', 'xpp_menu_entries_image_rows'),
    ('SETUP_ROOT', 'setup_table', 'setup_rows', 'setup_resources', 'xpp_menu_entries_setup_root_rows'),
]


@pytest.fixture(scope='module')
def headers(tmp_path_factory):
    spec = importlib.util.spec_from_file_location('xpp_layout_generate', GENERATOR)
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    out = tmp_path_factory.mktemp('xpp-layout')
    try:
        generator.generate(out, FIRMWARE)
    except (OSError, KeyError) as error:
        pytest.skip(str(error))
    return (out / 'xpp_menu_layout.h').read_text(), (out / 'xpp_menu_header.h').read_text()


def row_list(header, macro, symbols):
    """The `{key, child}` rows a generated XPP_STOCK_<macro>_ROW_LIST restates, children resolved."""
    match = re.search(rf'#define XPP_STOCK_{macro}_ROW_LIST \\\n((?:.*\\\n)*.*)', header)
    assert match, f'XPP_STOCK_{macro}_ROW_LIST is not defined'
    rows = []
    for key, child in re.findall(r'\{(0x[\da-f]+), ((?:\(unsigned int\))?\w+)\}', match.group(1)):
        name = child.removeprefix('(unsigned int)')
        rows.append((int(key, 16), symbols[name] if child.startswith('(unsigned int)') else int(name, 16)))
    count = re.search(rf'#define XPP_STOCK_{macro}_ROWS (\d+)', header)
    assert count and int(count.group(1)) == len(rows)
    return rows


def header_offset(layout, name):
    return next(int(field['offset']) for field in layout['table_header']['fields'] if field['name'] == name)


@pytest.mark.parametrize('macro, table, stock_rows, stock_resources, rows', LISTS)
def test_restated_stock_rows_match_the_firmware(headers, macro, table, stock_rows, stock_resources, rows):
    try:
        base, _, _ = xpp_mods.base_image(FIRMWARE)
    except (OSError, KeyError) as error:
        pytest.skip(str(error))
    layout_header, table_header = headers
    document = json.loads(TARGET.read_text())
    target = {k: int(v, 16) for k, v in document['symbols'].items()}
    layout = document['menu_layout']
    row_end = int(layout['row_end'], 16)

    count = 0                                                   # the stock list's rows, up to its end key
    while struct.unpack_from('<I', base.data, target[stock_rows] + 8 * count)[0] != row_end:
        count += 1
    words = struct.unpack_from(f'<{2 * count}I', base.data, target[stock_rows])
    assert row_list(layout_header, macro, target) == list(zip(words[0::2], words[1::2]))

    source = ENTRIES.read_text()
    # Outside X-Processor 4, a restated list is the stock rows and then the end row the engine appends before.
    assert re.search(r'#else\n#define STOCK_ROWS\(list\) list, \{ROW_END, 0\}\n#endif', source)
    assert re.search(rf'struct menu_row {rows}\[\w+ \+ \w+ \+ 1\] = \{{\n    STOCK_ROWS\(XPP_STOCK_{macro}_ROW_LIST\),\n\}};',
                     source)
    # The table's rows and resources words are the header's, and the engine replaces the stock arrays there.
    for field in ('rows', 'resources'):
        assert (f'_Static_assert(__builtin_offsetof(struct menu_table, {field}) == {header_offset(layout, field):#x},'
                in table_header)
    hooks = dict(re.findall(rf'FM_HOOK_WORD\(\(unsigned int\){table} \+ (ROWS|RESOURCES)_OFFSET, \w+, (\w+), FM_PHASE_STARTUP\);',
                            source))
    assert hooks == {'ROWS': stock_rows, 'RESOURCES': stock_resources}
    assert re.search(rf'FM_HOOK_WORD\(\(unsigned int\){table} \+ ROWS_OFFSET, {rows}, ', source)

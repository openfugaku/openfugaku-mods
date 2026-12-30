"""Stock's menu applies a row as its cursor lands on it: ui_apply_setting runs
with the page's setting and the row's key. For most pages that setting has no
handler. Where it has one and the row opens another page, a menu that opens
that page directly skips the step (MF ASSIST: FOCUS PEAK HIGHLIGHT chose a
color while peaking stayed off).

These rows are read from each camera's own tables and code, so a new camera or
a new row fails here until our menu's handling of it is named below."""
from pathlib import Path
import re
import struct

import pytest

from decomp.mods.lib.resources.stock_choice_inputs import StockInputs
from tools import firmware_registry as registry
from tools.bringup.reference_inputs import firmware_document

MODS = Path(__file__).resolve().parents[4]
EFFECTS = 'lib/action-provider-stock/exr2/effects.c'
ROWS = 'focalized-ui/rows_x70_110.c'
LDR_PC_TABLE = 0x979ff103  # ldrls pc, [pc, r3, lsl #2]

FIRMWARES = ('x70-110', 'xe2-411', 'xe2s-111', 'x100t-111')
# Setting: the source that keeps the row's option, or gives the page to stock.
HANDLED = {
    'MF_ASSIST': (EFFECTS, r'selectPageOption\([^)]*\)\s*\{\s*if \(x70_menu_node_setting\(row->parent\) != '
                           r'FM_STOCK_SETTING_MF_ASSIST\) return 0;\s*ui_apply_setting\(FM_STOCK_SETTING_MF_ASSIST, row->key\)'),
    'WORLDSELECT': ('focalized-ui/editor_time_difference_x70_110.c',
                    r'ui_apply_setting\(Focalized_timeDifferenceSettings_x70_110\[FOCALIZED_TIME_ZONE_SELECT\], 1\)'),
    # The white balance picker applies the mode, its temperature and its shift.
    **dict.fromkeys(('WB', 'WB_KELVIN', 'WB_TUNING'),
                    (ROWS, r'FOCALIZED_SETP_WB, \.key = -1, \.picker = &Focalized_whiteBalancePicker_x70_110')),
    # An option that opens a page (ISO AUTO) is applied, then opens it.
    'ISO': ('focalized-ui/MenuPicker.c',
            r'!Focalized_MenuPicker_apply\(picker, index\)\) return;[\s\S]*?option\.opens && picker->props\.open'),
    # The DRIVE button's own list.
    **dict.fromkeys(('CONTINUOUS', 'CONTINUOUS2'),
                    ('focalized-ui/shooting_drive_x70_110.c', r'drive->apply == qfn_stock_drive_apply')),
    # Stock's own screens.
    'EVF_CONTROL': (ROWS, r'FOCALIZED_SETP_EVF_CONTROL, \.key = -1, \.behavior = FOCALIZED_ROW_STOCK_FLOW'),
    **dict.fromkeys(('MNT_ADPT', 'CHD_COLOR'),
                    (ROWS, r'FOCALIZED_SETP_MNT_ADPT, \.key = -1, \.behavior = FOCALIZED_ROW_STOCK_FLOW')),
}


def _applied_settings(firmware):
    """The settings ui_apply_setting handles: its switch's entries other than the default."""
    entry = registry.load(firmware)
    function = firmware_document(entry)['facts']['mod_symbols']['value']['symbols']['ui_apply_setting']['address']
    for section in registry.mapped_manifest(entry)['sections']:
        if 'address' not in section:
            continue
        image = registry.ROOT / section['file']
        if section['address'] <= function < section['address'] + image.stat().st_size:
            break
    else:
        raise AssertionError(f'{firmware}: ui_apply_setting is in no mapped section')
    data = image.read_bytes()

    def word(address):
        return struct.unpack_from('<I', data, address - section['address'])[0]

    jump = next(at for at in range(function, function + 0x200, 4) if word(at) == LDR_PC_TABLE)
    first = last = None
    for at in range(jump - 16, jump, 4):
        code = word(at)
        if code & 0xfffff000 == 0xe2483000:    # sub r3, r8, #first
            first = code & 0xff
        elif code & 0xfffff000 == 0xe3530000:  # cmp r3, #last
            turn = 2 * (code >> 8 & 15)
            last = ((code & 0xff) >> turn | (code & 0xff) << (32 - turn)) & 0xffffffff
        elif code & 0xfff00000 == 0xe3000000:  # movw rN, #last
            last = code >> 4 & 0xf000 | code & 0xfff
    assert first is not None and last, f'{firmware}: ui_apply_setting has another switch'
    branch = word(jump + 4)
    assert branch >> 24 == 0xea
    default = jump + 12 + 4 * ((branch & 0xffffff) - ((branch & 0x800000) << 1))
    return {first + index for index in range(last + 1) if word(jump + 8 + 4 * index) != default}


def _rows_that_open_a_page(firmware):
    stock = StockInputs(firmware)
    names = {number: name.removeprefix('UI_SETP_') for name, number in stock.fact('menu_setting_names').items()}
    applied, nodes = _applied_settings(firmware), stock.graph.nodes
    return {(names[node['setting']], row['key']) for node in nodes.values() for row in node['rows']
            if node['setting'] in applied and row['child'] in nodes}


@pytest.mark.parametrize('firmware', FIRMWARES)
def test_every_row_applied_before_its_page_opens_is_handled(firmware):
    rows = _rows_that_open_a_page(firmware)
    assert ('MF_ASSIST', 2) in rows, 'the search no longer finds FOCUS PEAK HIGHLIGHT'
    missing = sorted(row for row in rows if row[0] not in HANDLED)
    assert not missing, (f'{firmware}: stock applies these rows before their page opens; '
                         f'make our menu do so and name where in HANDLED: {missing}')


@pytest.mark.parametrize('setting', HANDLED)
def test_the_named_handling_is_there(setting):
    source, pattern = HANDLED[setting]
    assert re.search(pattern, (MODS / source).read_text()), f'{setting}: {source} no longer does this'


def test_every_camera_that_links_our_menu_is_searched():
    import json
    linked = json.loads((MODS / 'lib/action-provider-stock/lib.json').read_text())['target_libs']
    cameras = {name for name, libs in linked.items() if 'action-provider-stock/exr2' in libs}
    assert cameras <= set(FIRMWARES)

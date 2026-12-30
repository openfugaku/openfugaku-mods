"""Q opens Focalized UI's Q screen while its function is QUICK MENU (xt3_q_button.h): the decision, and each body's facts
against its own stock firmware."""
import json
from pathlib import Path
import struct
import subprocess

import pytest

from decomp.mods.focalized_ui.tests.test_xp4_focal_facts import BODIES, defined_facts
from tools import firmware_registry as registry, stock_facts
from tools.bringup.locators import xp4_focal_menu_input as stock
from tools.ctest.ninja import HostBuilder, HostHeader, HostLink, HostObject

MOD = Path(__file__).resolve().parents[1]
ROOT = MOD.parents[2]
NOT_LISTED = 0xff
Q_KEY = 0x2b
# Per body: stock's {row, key code} table of the buttons, its setting conversion tables, and the two copies of
# its factory settings where they hold the buttons' functions, by index.
TABLES = {
    'xs10-311': dict(keys=0x013fd5f0, conversions=0x01788e80, factory=(0x0170a799, 0x017bdb05)),
    'xt4-212': dict(keys=0x013d9628, conversions=0x01700694, factory=(0x01679da5, 0x016a6169)),
    'xe4-201': dict(keys=0x013db490, conversions=0x01686384, factory=(0x015ffa99, 0x0162b169)),
}
FN_LIST_CONVERSION = 0x1d                  # the property of the FUNCTION (Fn) SETTING list


@pytest.mark.parametrize('body', BODIES)
def test_the_decision(body):
    facts = defined_facts(body)
    flags = ('-std=gnu99', '-Wall', '-Wextra', '-Werror',
             *(f'-D{name}={facts[name]:#x}u' for name in ('FOCAL_XP4_FN_INDEX_Q', 'FOCAL_XP4_FN_QUICK_MENU')))
    includes = (MOD, HostHeader('xpp_menu_entries.h', 'int xpp_menu_fn_index_owner(unsigned int index);\n'))
    check = HostObject(MOD / 'tests/xt3_q_button_check.c', flags, includes, optional_warnings=False)
    executable = HostBuilder(ROOT, cc='cc').build_check(HostLink(f'xt3-q-button-{body}', (check,)))
    subprocess.run([executable], check=True, timeout=10)


@pytest.fixture(scope='module', params=sorted(TABLES))
def firmware(request):
    try:
        _, images = stock.load_images(request.param)
    except (OSError, ValueError) as error:      # firmware not materialized
        pytest.skip(str(error))
    return request.param, TABLES[request.param], lambda address: stock._u32(images, address), images


def test_the_index_is_the_one_stock_gives_the_q_key(firmware):
    body, tables, word, _ = firmware
    rows = (word(tables['keys'] + 8 * i) for i in range(32))
    row = next(value & 0xff for value in rows if value >> 16 == Q_KEY)
    conversion = word(tables['conversions'] + 4 * FN_LIST_CONVERSION)
    assert word(conversion + 16 * row) == defined_facts(body)['FOCAL_XP4_FN_INDEX_Q']


def test_the_quick_menu_is_the_factory_function_of_q(firmware):
    body, tables, word, images = firmware
    facts = defined_facts(body)
    index, quick = facts['FOCAL_XP4_FN_INDEX_Q'], facts['FOCAL_XP4_FN_QUICK_MENU']
    for factory in tables['factory']:
        functions = stock._read(images, factory, index + 1)
        assert functions[index] == quick and functions.count(quick) == 1, functions.hex(' ')


def _button_rows(firmware):
    tree = json.loads(stock_facts.firmware_file(registry.load(firmware), 'menu-tree.generated.json').read_text(encoding='utf-8'))
    return {node['label']: node for node in tree['nodes']
            if node.get('path_labels', [])[1:2] == ['FUNCTION (Fn) SETTING'] and len(node['path']) == 3}


def test_stocks_list_names_q_on_the_x_t4_and_not_on_the_x_t3():
    rows = _button_rows('xt4-212')
    assert rows['Q']['row_key'] == 0xf
    assert [choice['key'] for choice in rows['Q']['choices'] if choice['label'] == 'QUICK MENU'] == [0x57]
    rows = _button_rows('xt3-511')
    assert 'R-DIAL' in rows and 'Q' not in rows
    choices = [choice['label'] for row in rows.values() for choice in row.get('choices', ())]
    assert 'IMAGE SIZE' in choices and 'QUICK MENU' not in choices
    facts = defined_facts('xt3-511')
    assert (facts['FOCAL_XP4_FN_INDEX_Q'], facts['FOCAL_XP4_FN_QUICK_MENU']) == (NOT_LISTED, NOT_LISTED)


def test_the_x_t4s_quick_menu_row_stores_the_fact(firmware):
    body, tables, word, _ = firmware
    if body != 'xt4-212':
        pytest.skip('its list has no captured captions')
    facts = defined_facts(body)
    conversion = word(tables['conversions'] + 4 * facts['FOCAL_XP4_PROPERTY_FN'])
    assert word(conversion + 16 * 0x57) == facts['FOCAL_XP4_FN_QUICK_MENU']

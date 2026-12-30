#!/usr/bin/env python3
"""Write fm_projection_keys.h from the selected firmware's menu facts.

The stock pages that accept records come from the firmware's located menu
roles and node symbols. A page the firmware lacks gets no macros, so a
record attached there is not emitted. Row anchors whose stock keys cannot be
read from a page relation use the EXR II stock menu occurrence bindings.
"""
from pathlib import Path
from hashlib import sha256

HERE = Path(__file__).resolve().parent
from decomp.mods.lib.menu import located_list
from decomp.mods.lib.resources.stock_choice_inputs import ROOT, StockInputError, StockInputs, run_generator
from decomp.tools import mod_stock_occurrences

# anchor: (located role, refusal label, C node symbol, role fallback)
ROLE_PAGES = {
    'shooting': ('shooting', 'SHOOTING MENU', 'ui_shooting_menu_node', False),
    'setup': ('setup', 'SET-UP', 'ui_setup_menu_node', False),
    'button_dial': ('button_dial', 'BUTTON/DIAL SETTING', 'ui_button_dial_menu_node', True),
    'save_data': ('save_data', 'SAVE DATA SET-UP', 'ui_save_data_menu_node', False),
}

# anchor: (C node symbol, refusal label)
SYMBOL_PAGES = {
    'screen_setup': ('ui_screen_setup_node', 'SCREEN SET-UP'),
    'power_management': ('ui_power_management_node', 'POWER MANAGEMENT'),
    'af_mf': ('ui_af_mf_setting_node', 'AF/MF SETTING'),
    'movie': ('ui_movie_menu_node', 'MOVIE SET-UP'),
    'raw_conversion': ('ui_raw_conversion_node', 'RAW CONVERSION'),
    'edit_custom_setting': ('ui_edit_custom_setting_node', 'EDIT/SAVE CUSTOM SETTING'),
    'select_custom_setting': ('ui_select_custom_setting_node', 'SELECT CUSTOM SETTING'),
}

PAGE_ORDER = ('shooting', 'setup', 'screen_setup', 'save_data', 'power_management', 'af_mf', 'movie',
              'raw_conversion', 'button_dial', 'edit_custom_setting', 'select_custom_setting')
MAX_ROWS = 1024


def _symbol_first_key(firmware, symbol, label):
    """One past the greatest stock key in a page's child table."""
    descriptor = firmware.fact('menu_tree')['descriptor']
    children = firmware.native_node(firmware.symbol(symbol))[6]
    keys = set()
    for index in range(MAX_ROWS + 1):
        key = firmware.word(children + index * descriptor['child_bytes'])
        child = firmware.word(children + index * descriptor['child_bytes'] + 4)
        if (key, child) == (descriptor['end_key'], 0):
            if not keys:
                raise StockInputError(f'{label} has no stock rows')
            return max(keys) + 1
        if index == MAX_ROWS or key in keys or (child and child & 3):
            raise StockInputError(f'{label} menu child table is unbounded or ambiguous')
        keys.add(key)
    raise StockInputError(f'{label} menu child table lacks a terminator')


def _page_keys(firmware):
    """{anchor: (first free key, C node symbol, node address)} the body has."""
    result = {}
    for anchor, (role, label, symbol, fallback) in ROLE_PAGES.items():
        try:
            if anchor == 'save_data':
                contract, symbol, _ = located_list.save_data(firmware)
            else:
                firmware.symbol(symbol)
                contract = located_list.contract(firmware, role, label, fallback=fallback)
        except StockInputError:
            continue
        result[anchor] = (contract['FIRST_KEY'], symbol, contract['NODE'])
    for anchor, (symbol, label) in SYMBOL_PAGES.items():
        try:
            address = firmware.symbol(symbol)
            first = _symbol_first_key(firmware, symbol, label)
        except StockInputError:
            continue
        result[anchor] = (first, symbol, address)
    return result


def _screen_setup_row_key(firmware, setup, screen):
    """The SET-UP row key that opens SCREEN SET-UP, from its child pointer."""
    try:
        descriptor = firmware.fact('menu_tree')['descriptor']
        children = firmware.native_node(setup)[6]
        found = []
        for index in range(MAX_ROWS):
            key = firmware.word(children + index * descriptor['child_bytes'])
            child = firmware.word(children + index * descriptor['child_bytes'] + 4)
            if key == descriptor['end_key']:
                break
            if child == screen:
                found.append(key)
    except StockInputError:
        return None
    return found[0] if len(found) == 1 else None


def _row_anchors(firmware):
    try:
        stock = mod_stock_occurrences.read(firmware.firmware_id, firmware.entry['source']['sha256'])
    except mod_stock_occurrences.OccurrenceError as error:
        raise StockInputError(str(error)) from error
    for path in stock.inputs:
        firmware.inputs[str(path.relative_to(ROOT))] = sha256(path.read_bytes()).hexdigest()
    return {row.anchor: row for row in stock.rows.values()}


def _key_macros(anchor, first, symbol):
    upper = anchor.upper()
    return [
        f'#define FM_PROJECTION_{upper}_FIRST_KEY {first:#x}',
        f'#define FM_PROJECTION_PARENT_{anchor} (&{symbol})',
        f'#define FM_PROJECTION_KEY_{anchor}(index) \\',
        f'    FM_PROJECTION_KEY(FM_PROJECTION_{upper}_FIRST_KEY, index)',
        '',
    ]


def _after_macros(anchor, page, key):
    return [
        f'#define FM_PROJECTION_AFTER_PARENT_{anchor} FM_PROJECTION_PARENT_{page}',
        f'#define FM_PROJECTION_AFTER_KEY_{anchor}(index) FM_PROJECTION_KEY_{page}(index)',
        f'#define FM_PROJECTION_AFTER_{anchor} X70_MENU_AFTER({key:#x})',
        '',
    ]


def _replace_macros(anchor, page, key):
    """A tree that takes a stock row's place: the record belongs to the row's
    page, keeps the row's key, and lib/menu replaces the row (replace_stock)."""
    return [
        f'#define FM_PROJECTION_REPLACE_{anchor} 1',
        f'#define FM_PROJECTION_REPLACE_PARENT_{anchor} FM_PROJECTION_PARENT_{page}',
        f'#define FM_PROJECTION_REPLACE_KEY_{anchor} {key:#x}',
        '',
    ]


def generate(out, firmware_id):
    firmware = StockInputs(firmware_id)
    pages = _page_keys(firmware)
    rows = _row_anchors(firmware)
    lines = ['/* Generated from the selected firmware menu_tree facts. */',
             '#ifndef FM_PROJECTION_KEYS_H', '#define FM_PROJECTION_KEYS_H', '',
             '#include "x70_menu.h"', '#include "x70_menu_types.h"', '']
    for anchor in PAGE_ORDER:
        if anchor in pages:
            lines.append(f'extern struct x70_menu_node {pages[anchor][1]};')
    lines += ['', '#define FM_PROJECTION_KEY(first, index) ((int)(first) + 0x1000 + (int)(index))', '']
    for anchor in PAGE_ORDER:
        if anchor in pages:
            lines += _key_macros(anchor, *pages[anchor][:2])
    if 'screen_setup' in pages and 'setup' in pages:
        key = _screen_setup_row_key(firmware, pages['setup'][2], pages['screen_setup'][2])
        if key is not None:
            lines += _after_macros('screen_setup', 'setup', key)
    for anchor, item in sorted(rows.items()):
        if item.page in pages:
            lines += _after_macros(anchor, item.page, item.key)
            lines += _replace_macros(anchor, item.page, item.key)
    lines += ['#endif', '']
    out.mkdir(parents=True, exist_ok=True)
    (out / 'fm_projection_keys.h').write_text('\n'.join(lines))
    return firmware.inputs


if __name__ == '__main__':
    run_generator(generate)

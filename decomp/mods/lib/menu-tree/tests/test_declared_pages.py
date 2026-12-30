"""Pages a row at a time: the rows a declared page lists, and the tree's copy.

FUJIMOD and DEVTOOLS still hold hand-written lib/menu rows while their last
children are being migrated. The build writes the page's own record, and a
moved row attached `IN` the page with `ORDER(n)` keeps `n` as its key, so the
rows and the hand-written ones keep their place. The tree lists the page's
declared rows; the stock body says which hand-written row is which.
"""
from pathlib import Path
import hashlib
import json
import re

import pytest

HERE = Path(__file__).resolve()
from decomp.mods.lib.tests import modtest  # noqa: E402

FUJIMOD_ROWS = {
    'recipe_exif_item': (4, 'RECIPE IN EXIF'),
    'disposable_item': (5, 'DISPOSABLE'),
    'zone_focus_item': (6, 'ZONE FOCUS'),
    'hud_layout_item': (8, 'HUD LAYOUT'),
    'pixel_map_item': (9, 'PIXEL MAPPING'),
    'hide_films_item': (0x1a3, 'HIDE FILMS'),
    'fm_features_shooting_row': (0x1a4, 'HIDE FEATURES'),
}
ZONE_ROWS = {
    'zone_readout_item': (1, 'ZONE READOUT'),
    'zone_in_af_item': (2, 'SHOW IN AF'),
    'zone_coc_item': (3, 'CIRCLE OF CONFUSION'),
    'zone_units_item': (4, 'UNITS'),
}
DEVTOOLS_ROWS = {
    'usb_debug_item': (0, 'USB DEBUGGING'),
    'build_overlay_item': (2, 'BUILD OVERLAY'),
    'bug_report_shortcut_item': (3, 'BUG REPORT SHORTCUT'),
    'screen_overlay_rendering_item': (4, 'OVERLAY RENDERING'),
}


def manifest(build):
    return {item['name']: item for item in
            json.loads((Path(build) / 'menu-manifest.json').read_text())['items']}


def children(items, page):
    address = items[page]['address']
    return {item['name']: (item['key'], item['label_text'])
            for item in items.values() if item.get('parent_item') == address}


NODE = re.compile(
    r'\{\s*(?:"((?:\\.|[^"\\])*)"|0)\s*,\s*(0x[0-9a-f]+)\s*,\s*(0x[0-9a-f]+)\s*,'
    r'\s*(0x[0-9a-f]+)\s*,\s*(\d+)\s*,\s*FM_(\w+)\s*\}')
ACTION = re.compile(r'#define FM_ACTION_(\w+) (0x[0-9a-f]+)u')


def generated(build, library, header):
    """One generated header of `library`, found by the hash the build records."""
    build = Path(build)
    manifest = json.loads((build / 'manifest.json').read_text())
    item = next(entry for entry in manifest['libs'] if entry['name'] == library)
    wanted = item['assets']['outputs'][header]
    for path in (build.parents[2] / 'generated').glob(f'*/gen/{header}'):
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != wanted:
            continue
        return data.decode()
    raise AssertionError(f'the generated {header} is missing')


def tree_nodes(build):
    """The generated tree table: label, children and kind of every node."""
    nodes = [dict(label=match.group(1) or '', parent=int(match.group(2), 16),
                  first=int(match.group(3), 16), ref=int(match.group(4), 16),
                  children=int(match.group(5)), kind=match.group(6))
             for match in NODE.finditer(generated(build, 'actions', 'fm_menu_declarations.h'))]
    assert nodes, 'the generated header holds no tree table'
    return nodes


def action_names(build):
    return {int(match.group(2), 16): match.group(1) for match in ACTION.finditer(
        generated(build, 'actions', 'fm_action_declarations.h'))}


def tree_names(nodes, actions, title):
    """The declared rows under the page titled `title`."""
    first = 0x3000
    by_number = {first + index: node for index, node in enumerate(nodes)}
    root = next(node for node in nodes if node['kind'] == 'MenuKind_PAGE' and node['label'] == title)
    found, pending = set(), [by_number[root['first'] + offset] for offset in range(root['children'])]
    while pending:
        node = pending.pop()
        if node['kind'] in ('MenuKind_VALUE', 'MenuKind_COMMAND'):
            found.add(actions[node['ref']])
        elif node['kind'] == 'MenuKind_PAGE':
            found.add('PAGE:' + node['label'])
        pending += [by_number[node['first'] + offset] for offset in range(node['children'])]
    return found


@pytest.mark.timeout(180)
def test_the_fujimod_page_lists_moved_and_hand_written_rows():
    build = modtest.shared('x70-release')
    items = manifest(build)
    page = items['fujimod_page_item']
    assert (page['label_text'], bool(page['page'])) == ('FUJIMOD', True)
    assert children(items, 'fujimod_page_item') == FUJIMOD_ROWS
    assert children(items, 'zone_focus_item') == ZONE_ROWS
    assert tree_names(tree_nodes(build), action_names(build), 'FUJIMOD') == {
        'PAGE:DISPOSABLE', 'disposable_roll', 'disposable_recipe', 'disposable_start', 'disposable_resume',
        'disposable_wind', 'PAGE:END ROLL & RESET', 'disposable_end_cancel', 'disposable_end_ok',
        'PAGE:ZONE FOCUS', 'recipe_exif', 'zone_readout', 'zone_in_af', 'zone_coc',
        'zone_units', 'hud_layout', 'pixel_map', 'PAGE:HIDE FILMS'}


@pytest.mark.timeout(180)
def test_the_devtools_page_lists_moved_rows():
    build = modtest.shared('x70-release')
    items = manifest(build)
    page = items['dev_tools_item']
    assert (page['label_text'], bool(page['page'])) == ('DEVTOOLS', True)
    assert children(items, 'dev_tools_item') == DEVTOOLS_ROWS
    assert tree_names(tree_nodes(build), action_names(build), 'DEVTOOLS') == {
        'usb_debug', 'build_overlay', 'bug_report_shortcut', 'screen_overlay_rendering'}

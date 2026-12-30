#!/usr/bin/env python3
"""Write fm_stock_menu_facts.h for an X-Processor 4 body's stock menus.

X-Processor 4 menus have no `menu_roots` fact. Their roots are the keyed list
that `menu_table_by_key` walks: 8-byte records `{u16 key, padding, table}`
ended by a zero table. The reviewed target's `menu_layout` block already names
that list (`key_list`) and stock's table array (`table_array`, a table's id
selects it there), so this generator reads them from the target instead of
from a fact. The table header (`struct menu_table`) and the row-list end key
are lib/menu/xpp-layout's (`xpp_menu_header.h`). The UI mode word and its
values come from the `ui_mode` and `ui_modes` facts, as in the EXR II
generator.

The stock tab roots (their keys and order) come from the menu tree the probe
captured in the emulator (the firmware's `menu_tree`, menu-tree.generated.json).
Their roles are named from that capture's tab titles; the image test checks each
title against the firmware's own name for that table (`UI_MENU_TBLID_`).

What differs between bodies is data: `bodies/<firmware>.json` names, by the
captured labels of the tab and the rows that lead to them,

- `page_anchors`, `row_anchors`: the shared places (lib/stock-menu/include/
  fm_stock_menu.h) the body maps, written as the keys of those rows. A page
  anchor names a page and a row anchor a value row, as on the other bodies. An
  anchor whose node is of another sort here, or whose setting this menu does
  not list, is left out.
- `sections`: the grouped SHOOTING MENU's sections (focalized-ui's
  xt3_menu_tree.c draws it with raised group rows) in order, each the captured
  tab whose rows it lists and the rows it lists first, in that order. A section
  that takes the `remaining` rows then lists every row of its tab that no
  section names, in stock's order, FujiMod's stock-table rows (keys from
  0x7f10) among them. SET UP stays a tab of its own.
  A section of a tab the capture never listed names its `tab_key`; its title is
  the tab page's own. These are the movie position's, whose first tab and record
  mode are target defines (MOVIE_TAB and MOVIE_MODE below).
- `display_adjustments`, `quick_menu_slots`, `stock_lists`, `row_choice_lists`,
  `back_restores`, `tone_editors`: tables the provider or its front end treats
  apart (LISTS below says how), by their property. The capture must hold a
  table of that property under the row named; one it never listed (a movie twin)
  names its `setting` instead.
- `grouped_lists`, `check_boxes`, `unchecked_lists`, `opening_lists`,
  `command_pages`, `immediate_commands`, `hidden_rows`,
  `movie_lists`, `captions`, `option_names`, `paged_lists`: how a menu of
  rows shows what stock draws on screens of its own (OPTIONAL_LISTS and name_lines below). A body without
  them leaves those rows to stock's menu.
- `shift_grids`: live pickers whose options open the white balance shift grid,
  named the same way, with the settings of the grid's `red` and `blue` steps.

A missing input is a target-input refusal that names it.

Run by the build as `generate.py --out OUT --target TARGET --inputs RECEIPT`
(decomp/tools/modassets.py, "generate").
"""
import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
BODIES = HERE / 'bodies'
ROOT = HERE.parents[4]

from tools import firmware_registry as registry  # noqa: E402
from tools import stock_facts


class StockInputError(ValueError):
    """The target lacks a required, positively located input (exit 78, as lib/resources' generators).

    Defined here rather than imported from lib/resources/stock_choice_inputs, whose import
    resolves a decomp build target; this generator reads only JSON documents."""

MODES = ('rec', 'play', 'setup_rec', 'setup_play')
ROLES = {'playback': 'PLAYBACK', 'setup': 'SET UP', 'shooting': 'SHOOTING'}

ANCHOR_KEYS = 2  # row keys an anchor's path holds after its tab

# The body's lists of option tables: the macro each becomes, and what it says of them.
LISTS = (
    ('display_adjustments', 'DISPLAY_PROPERTIES',
     'Display adjustments: their sliders draw over the live image.'),
    ('quick_menu_slots', 'QUICK_SLOT_PROPERTIES',
     'EDIT/SAVE QUICK MENU: the Q slots, one property for each.'),
    ('stock_lists', 'STOCK_LISTS',
     'Lists whose rows are commands or screens of stock\'s: stock\'s menu runs them.'),
    ('row_choice_lists', 'ROW_CHOICE_LISTS',
     'Lists whose cursor row is the setting, with settings of its own below it: stock\'s menu runs them,'
     ' and their row shows the row held.'),
    ('back_restores', 'BACK_RESTORES',
     'Live pickers whose BACK gives back the option they opened on.'),
    ('tone_editors', 'TONE_EDITORS',
     'Pages of HIGHLIGHT and SHADOW alone, which the body draws as one tone curve editor.'),
)
# Lists a body may leave out.
OPTIONAL_LISTS = (
    ('grouped_lists', 'GROUPED_LISTS',
     'Lists whose captioned rows open settings of their own (MF ASSIST): shown as one list, a row with settings'
     ' stands for each of them, and choosing one stores the row, then its setting, as stock\'s two screens do.'),
    ('check_boxes', 'CHECK_BOXES',
     'Settings stock draws as check boxes: two options without a word, key 0 checked and key 1 clear.'),
    ('unchecked_lists', 'UNCHECKED_LISTS',
     'Settings stock\'s own menu stores without its dependency test, which answers no for their rows (AREA'
     ' SETTING\'s zones).'),
    ('opening_lists', 'OPENING_LISTS',
     'Lists of plain options whose rows open pages in stock that the body opens itself (EDIT/SAVE QUICK MENU).'),
    ('command_pages', 'COMMAND_PAGES',
     'Lists whose rows are commands of stock\'s own (FORMAT\'s slots, RESET\'s menus): a page here, whose rows each'
     ' open stock\'s menu at that command.'),
    ('movie_lists', 'MOVIE_LISTS',
     'Settings and pages of the movie menu that act only with the STILL/MOVIE lever at MOVIE: stock\'s applier'
     ' of the others leaves the still modes for the movie one.'),
)
SECTION_END = 0xffff  # ends a section's row keys
# The target defines of a body whose movie position has a menu of its own: the key of that menu's first tab, and the
# record mode of the position. The names and the way are those of lib/focal/xpp-menu-model's STOCK look (#4454).
MOVIE_TAB, MOVIE_MODE = 'FOCALIZED_XT3_MOVIE_FIRST_TAB_KEY', 'FOCAL_XT3_RECORD_MODE_MOVIE'


def _number(value):
    return int(value, 0) if isinstance(value, str) else value


def layout(target, firmware_id):
    """The keyed root list and the table array from the target's menu_layout."""
    block = target.get('menu_layout')
    if not isinstance(block, dict):
        raise StockInputError(f'{firmware_id}: target has no menu_layout block')
    keys = block.get('key_list')
    if not isinstance(keys, dict) or any(name not in keys for name in ('address', 'key_bytes', 'stride')):
        raise StockInputError(f'{firmware_id}: menu_layout lacks key_list address, key_bytes or stride')
    if _number(keys['key_bytes']) != 2 or _number(keys['stride']) != 8:
        raise StockInputError(f'{firmware_id}: key_list is not 8-byte records with a u16 key')
    array = _number(block.get('table_array'))
    if type(array) is not int:
        raise StockInputError(f'{firmware_id}: menu_layout lacks table_array')
    capacity = block.get('capacity')
    top = _number(capacity.get('stock_table_id_max')) if isinstance(capacity, dict) else None
    pages = _number(capacity.get('pages')) if isinstance(capacity, dict) else None
    if type(top) is not int or type(pages) is not int:
        raise StockInputError(f'{firmware_id}: menu_layout capacity lacks stock_table_id_max or pages')
    first, last = menu_numbers()
    # The provider gives the engine's pages the numbers just below the root's (provider.c ENGINE_FIRST).
    if top >= last - 1 - pages - first:
        raise StockInputError(f'{firmware_id}: stock table id {top:#x} reaches the engine pages\' numbers')
    return dict(key_list=_number(keys['address']), stride=_number(keys['stride']), table_array=array,
                table_id_max=top)


def menu_numbers():
    """The first and last stock menu numbers (lib/actions fm_id.h) the page numbers are offsets in."""
    text = (ROOT / 'decomp/mods/lib/actions/include/fm_id.h').read_text()
    numbers = {name: int(match.group(1), 16) for name in ('FIRST', 'LAST')
               if (match := re.search(rf'#define FM_ID_STOCK_MENU_{name}\s+(0x[0-9a-fA-F]+)u', text))}
    if len(numbers) != 2:
        raise StockInputError('fm_id.h names no stock menu number range')
    return numbers['FIRST'], numbers['LAST']


def tabs(tree, firmware_id):
    """Stock tab roots in menu order: [(title, key)], and the role keys named by their titles."""
    found = [(tab.get('tab'), tab.get('tab_key')) for tab in tree.get('tabs', [])]
    if not found or any(type(key) is not int or not isinstance(title, str) for title, key in found):
        raise StockInputError(f'{firmware_id}: captured menu tree lacks titled tab keys')
    ordered = []
    for title, key in found:
        if (title, key) not in ordered:
            ordered.append((title, key))
    by_title = {}
    for title, key in ordered:
        if by_title.setdefault(title, key) != key:
            raise StockInputError(f'{firmware_id}: captured tab {title} has two keys')
    roles = {}
    for role, title in ROLES.items():
        if title not in by_title:
            raise StockInputError(f'{firmware_id}: captured menu tree lacks the {title} tab')
        roles[role] = by_title[title]
    return ordered, roles


def anchor_keys(tree, firmware_id, title, labels):
    """The stock keys of the captured rows `labels` names below tab `title`, in path order."""
    keys = []
    for depth in range(len(labels)):
        path = list(labels[:depth + 1])
        found = [node.get('row_key') for node in tree.get('nodes', [])
                 if node.get('tab') == title and node.get('path_labels') == path]
        if len(found) != 1 or type(found[0]) is not int:
            raise StockInputError(f'{firmware_id}: captured menu tree has {len(found)} rows '
                                  f'{title}/{"/".join(path)}')
        keys.append(found[0])
    return keys


def anchor_lines(name, anchors, tree, firmware_id, by_title):
    entries = []
    for anchor, (title, *labels) in anchors.items():
        if title not in by_title:
            raise StockInputError(f'{firmware_id}: captured menu tree lacks the {title} tab')
        keys = anchor_keys(tree, firmware_id, title, labels)
        keys += [None] * (ANCHOR_KEYS - len(keys))
        args = [f'{by_title[title]:#x}u'] + [f'{key:#x}u' if key is not None else 'FM_STOCK_MENU_NO_KEY'
                                             for key in keys]
        entries.append(f'    X(FM_STOCK_MENU_PLACE_{anchor.upper()}, {", ".join(args)})')
    return [f'#define {name}(X) \\', ' \\\n'.join(entries)]


def section_lines(sections, tree, firmware_id, by_title):
    """FM_STOCK_MENU_SECTIONS: {title, tab key, remaining, {row keys, SECTION_END}} for each section."""
    entries, longest, taken = [], 0, set()
    for section in sections:
        labels, remaining = section['rows'], section['remaining']
        if 'tab_key' in section:
            if labels or not remaining:
                raise StockInputError(f'{firmware_id}: section {section["tab_key"]} names rows of a tab the '
                                      'captured menu tree lacks')
            entries.append(f'    {{0, {_number(section["tab_key"]):#x}u, 1, {{FM_STOCK_MENU_SECTION_END}}}},')
            continue
        title, tab = section['title'], section['tab']
        if tab not in by_title:
            raise StockInputError(f'{firmware_id}: captured menu tree lacks the {tab} tab')
        keys = [anchor_keys(tree, firmware_id, tab, (label,))[0] for label in labels]
        for key in keys:
            if not 0 <= key < SECTION_END or (tab, key) in taken:
                raise StockInputError(f'{firmware_id}: section {title} row {key:#x} is out of range or taken')
            taken.add((tab, key))
        longest = max(longest, len(keys))
        listed = ', '.join([f'{key:#x}' for key in keys] + ['FM_STOCK_MENU_SECTION_END'])
        entries.append(f'    {{"{title}", {by_title[tab]:#x}u, {int(remaining)}, {{{listed}}}}},')
    return ['', '/* The grouped SHOOTING MENU\'s sections in order: {title, tab key, remaining, row keys}.',
            ' * Without a title it takes the tab page\'s. It lists its keys\' rows of its tab first, then, when it takes the remaining rows,',
            ' * every row of its tab that no section names, in stock\'s order. */',
            f'#define FM_STOCK_MENU_SECTION_END {SECTION_END:#x}u',
            f'#define FM_STOCK_MENU_SECTION_COUNT {len(sections)}u',
            f'#define FM_STOCK_MENU_SECTION_KEYS {longest + 1}u',
            '#define FM_STOCK_MENU_SECTIONS \\', ' \\\n'.join(entries)]


def toggle_lines(tree, firmware_id):
    """The option-table properties of the values the probe captured as ON/OFF toggles.

    Stock gives each ON and OFF its own message id, so the provider cannot tell a toggle by its
    options; the capture names them by their text."""
    found = sorted({node.get('property') for node in tree.get('nodes', []) if node.get('ok_action') == 'toggle'})
    if not found or any(type(value) is not int or not 0 < value <= 0xffff for value in found):
        raise StockInputError(f'{firmware_id}: captured menu tree lacks toggle properties')
    shared = sorted({node['property'] for node in tree['nodes']
                     if node.get('property') in found and node.get('ok_action') != 'toggle'})
    if shared:
        raise StockInputError(f'{firmware_id}: toggle properties {shared} also hold other values')
    return ['', '/* Option-table properties of the values the probe captured as ON/OFF toggles. */',
            '#define FM_STOCK_MENU_TOGGLE_PROPERTIES { ' + ', '.join(f'{value:#x}' for value in found) + ' }']


def list_values(name, items, tree, firmware_id):
    """The properties of one of the body's lists, each found under its row of the capture."""
    values = []
    for item in items:
        value = _number(item['property'])
        if not 0 < value <= 0xffff or value in values:
            raise StockInputError(f'{firmware_id}: {name} property {value:#x} is out of range or repeated')
        if 'row' in item:
            tab, *labels = item['row']
            if not any(node.get('property') == value and node.get('tab') == tab
                       and node.get('path_labels') == labels for node in tree.get('nodes', [])):
                raise StockInputError(f'{firmware_id}: captured menu tree has no table {value:#x} '
                                      f'under {"/".join(item["row"])}')
        elif not item.get('setting'):
            raise StockInputError(f'{firmware_id}: {name} property {value:#x} names no row or setting')
        if item.get('children'):  # every table the rows of this page open
            path = item['row'][1:]
            values += [node['property'] for node in tree['nodes'] if node.get('tab') == item['row'][0]
                       and node.get('path_labels', [])[:-1] == path and node.get('child_has_rows')
                       and node['property'] not in values]
            continue
        values.append(value)
    return values


def list_lines(body, tree, firmware_id):
    """The body's lists of option tables by property, each ended by 0 (no table's property)."""
    lines = ['']
    for name, macro, what in LISTS:
        values = list_values(name, body[name], tree, firmware_id)
        lines += [f'/* {what} */', f'#define FM_STOCK_MENU_{macro} {{ '
                  + ', '.join(f'{value:#x}' for value in (*values, 0)) + ' }']
    for name, macro, what in OPTIONAL_LISTS:
        values = list_values(name, body.get(name, ()), tree, firmware_id)
        lines += [f'/* {what} */', f'#define FM_STOCK_MENU_{macro} {{ '
                  + ', '.join(f'{value:#x}' for value in (*values, 0)) + ' }']
    lines += name_lines(body, tree, firmware_id)
    grids = body['shift_grids']
    values = [f'{{{value:#x}, {{{_number(item["red"]):#x}, {_number(item["blue"]):#x}}}}}'
              for item, value in zip(grids, list_values('shift_grids', grids, tree, firmware_id))]
    return lines + ['/* Live pickers whose options open the white balance shift grid: {the picker, its red and blue '
                    'steps}. */', '#define FM_STOCK_MENU_SHIFT_GRIDS { ' + ', '.join((*values, '{0, {0, 0}}')) + ' }']


def _text(text, firmware_id, empty=False):
    if text == '' and empty:
        return '""'
    if not text or len(text) > 40 or not text.isascii() or not text.isprintable() or set(text) & set('"\\'):
        raise StockInputError(f'{firmware_id}: caption {text!r} is empty, too long or not plain ASCII')
    return f'"{text}"'


def name_lines(body, tree, firmware_id):
    """The words for rows and options stock draws without any, and the lists whose options open a page."""
    captions = body.get('captions', ())
    rows = [f'{{{value:#x}, {_text(item["caption"], firmware_id)}}}'
            for item, value in zip(captions, list_values('captions', captions, tree, firmware_id))]
    names, taken = [], set()
    for item in body.get('option_names', ()):
        value, key = _number(item['property']), _number(item['key'])
        if not 0 < value <= 0xffff or not 0 <= key <= 0xffff or (value, key) in taken:
            raise StockInputError(f'{firmware_id}: option name {value:#x}/{key:#x} is out of range or repeated')
        taken.add((value, key))
        names.append(f'{{{value:#x}, {key:#x}, {_text(item["name"], firmware_id, empty=True)}}}')
    immediate = [f'{{{value:#x}, {_number(item["key"]):#x}}}' for item, value in
                 zip(body.get('immediate_commands', ()),
                     list_values('immediate_commands', body.get('immediate_commands', ()), tree, firmware_id))]
    # One page may leave out several rows, so each is looked up on its own.
    hidden = [f'{{{list_values("hidden_rows", [item], tree, firmware_id)[0]:#x}, {_number(item["key"]):#x}}}'
              for item in body.get('hidden_rows', ())]
    if len(set(hidden)) != len(hidden):
        raise StockInputError(f'{firmware_id}: hidden_rows names a row twice')
    paged = body.get('paged_lists', ())
    pages = [f'{{{value:#x}, {_number(item.get("key", 0xffff)):#x}, {_number(item.get("page", 0)):#x}}}'
             for item, value in zip(paged, list_values('paged_lists', paged, tree, firmware_id))]
    return ['/* Rows of a page of commands that stock runs at once, without a question: {the page\'s property, the',
            ' * row\'s key}. The way to one ends on it, before its OK. */',
            '#define FM_STOCK_MENU_IMMEDIATE_COMMANDS { ' + ', '.join((*immediate, '{0, 0}')) + ' }',
            '/* Rows of a page of commands that is only there to leave the page in stock: {property, key}. */',
            '#define FM_STOCK_MENU_HIDDEN_ROWS { ' + ', '.join((*hidden, '{0, 0}')) + ' }',
            '/* Captions of the rows that open these lists or pages, where stock draws none (MOVIE MODE\'s three',
            ' * lists): {property of the list or page, its caption}. */',
            '#define FM_STOCK_MENU_CAPTIONS { ' + ', '.join((*rows, '{0, 0}')) + ' }',
            '/* Names of options stock draws without words: {property, key, name}. */',
            '#define FM_STOCK_MENU_OPTION_NAMES { ' + ', '.join((*names, '{0, 0, 0}')) + ' }',
            '/* Lists one of whose options opens a page: {property, that option\'s key, the page\'s property}.',
            ' * Stock shows the page only while the option is held, and its rows are enabled only then. A list whose',
            ' * every option opens a page has key 0xffff and page 0. */',
            '#define FM_STOCK_MENU_PAGED_LISTS { ' + ', '.join((*pages, '{0, 0, 0}')) + ' }']


def movie_lines(body, target, firmware_id):
    """The movie position's tabs, or 0 on a body with one table of tabs."""
    defines = target.get('defines', {})
    tab, mode = _number(defines.get(MOVIE_TAB, 0)), defines.get(MOVIE_MODE)
    if not tab and any('tab_key' in section for section in body['sections']):
        raise StockInputError(f'{firmware_id}: sections of the movie position\'s tabs, but no {MOVIE_TAB}')
    if tab and mode is None:
        raise StockInputError(f'{firmware_id}: the target lacks {MOVIE_MODE}, the movie position\'s record mode')
    return ['', '/* The first tab of the movie position\'s own tab table, and the record mode of that position;',
            ' * 0: one table holds every tab. */',
            f'#define FM_STOCK_MENU_MOVIE_TAB {tab:#x}u',
            f'#define FM_STOCK_MENU_MOVIE_MODE {_number(mode) if tab else 0:#x}u']


def generate(out, firmware_id):
    entry = registry.load(firmware_id)
    inputs = {}

    def read(path):
        data = path.read_bytes()
        inputs[str(path.relative_to(ROOT))] = sha256(data).hexdigest()
        return json.loads(data)

    target_path = ROOT / 'decomp/mods/targets' / f'{firmware_id}.json'
    fact_path = stock_facts.firmware_file(entry, 'facts.json')
    tree_path = (stock_facts.firmware_file(entry, registry.path(entry, 'menu_tree').name)
                 if 'menu_tree' in entry.get('paths', {}) else None)
    body_path = BODIES / f'{firmware_id}.json'
    for path, what in ((target_path, 'target'), (fact_path, 'facts document'), (tree_path, 'captured menu tree'),
                       (body_path, 'menu body document (bodies/)')):
        if path is None or not path.is_file():
            raise StockInputError(f'{firmware_id}: no {what}')
    target = read(target_path)
    if target.get('firmware') != firmware_id or target.get('firmware_sha256') != entry['source']['sha256']:
        raise StockInputError(f'{firmware_id}: target identity differs')
    document = read(fact_path)
    if (document.get('firmware_id') != firmware_id
            or document.get('firmware_sha256') != entry['source']['sha256']):
        raise StockInputError(f'{firmware_id}: stock inputs fact identity differs')
    tree = read(tree_path)
    if tree.get('firmware') != firmware_id:
        raise StockInputError(f'{firmware_id}: captured menu tree identity differs')
    menu_body = read(body_path)
    if menu_body.get('firmware') != firmware_id:
        raise StockInputError(f'{firmware_id}: menu body document identity differs')
    facts = document.get('facts')

    def value(name):
        item = facts.get(name) if isinstance(facts, dict) else None
        if not isinstance(item, dict) or item.get('value') is None:
            raise StockInputError(f'{firmware_id}: no {name} fact')
        return item['value']

    modes = value('ui_modes')
    if (not isinstance(modes, dict) or any(name not in modes for name in MODES)
            or any(type(modes[name]) is not int for name in MODES)):
        raise StockInputError(f'{firmware_id}: ui_modes lacks rec, play, setup_rec or setup_play')
    menu = layout(target, firmware_id)
    ordered, roles = tabs(tree, firmware_id)
    lines = [f'/* Generated by generate.py for {firmware_id} from its target key list, '
             'menu facts and captured tabs. */',
             '#ifndef FM_STOCK_MENU_FACTS_H', '#define FM_STOCK_MENU_FACTS_H', '']
    lines.append(f'#define FM_STOCK_MENU_MODE_ADDRESS {value("ui_mode"):#x}u')
    for name in MODES:
        lines.append(f'#define FM_STOCK_MENU_MODE_{name.upper()} {modes[name]}u')
    lines += ['', '/* Keyed roots: {u16 key, padding, table} records ended by a zero table. */',
              '#define FM_STOCK_MENU_ROOTS_KEYED 1',
              f'#define FM_STOCK_MENU_KEY_LIST {menu["key_list"]:#x}u',
              f'#define FM_STOCK_MENU_KEY_STRIDE {menu["stride"]}u',
              '/* Stock table array: a table\'s id selects it. */',
              f'#define FM_STOCK_MENU_TABLE_ARRAY {menu["table_array"]:#x}u',
              '/* The highest id of a stock table: ids above it are the engine\'s pages\' numbers. */',
              f'#define FM_STOCK_MENU_TABLE_ID_MAX {menu["table_id_max"]:#x}u', '']
    for role in ROLES:
        lines.append(f'#define FM_STOCK_MENU_{role.upper()}_ROOT {roles[role]:#x}u')
    lines.append(f'#define FM_STOCK_MENU_TAB_COUNT {len(ordered)}u')
    lines.append('#define FM_STOCK_MENU_TAB_KEYS { ' + ', '.join(f'{key:#x}u' for _, key in ordered) + ' }')
    by_title = dict(ordered)
    lines += ['', '/* Places (lib/stock-menu) by the keys that lead to them: the tab\'s key, then',
              ' * the stock row keys below it, FM_STOCK_MENU_NO_KEY past the last. A page',
              ' * anchor names the tab, or the page its last row opens; a row anchor names',
              ' * its last row. */',
              '#define FM_STOCK_MENU_NO_KEY 0xffffffffu']
    lines += anchor_lines('FM_STOCK_MENU_PAGE_ANCHORS', menu_body['page_anchors'], tree, firmware_id, by_title)
    lines += anchor_lines('FM_STOCK_MENU_ROW_ANCHORS', menu_body['row_anchors'], tree, firmware_id, by_title)
    lines += section_lines(menu_body['sections'], tree, firmware_id, by_title)
    lines += toggle_lines(tree, firmware_id)
    lines += list_lines(menu_body, tree, firmware_id)
    lines += movie_lines(menu_body, target, firmware_id)
    lines += ['', '#endif']
    out.mkdir(parents=True, exist_ok=True)
    (out / 'fm_stock_menu_facts.h').write_text('\n'.join(lines) + '\n')
    return inputs


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    args = parser.parse_args(argv)
    target = json.loads(args.target.read_text())
    entry = registry.load(target['firmware'])
    if entry['source']['sha256'] != target['firmware_sha256']:
        raise ValueError('Asset target identity differs from registered firmware')
    try:
        inputs = generate(args.out, target['firmware'])
    except StockInputError as error:
        sys.stderr.write(json.dumps(dict(kind='target-input', message=str(error))))
        raise SystemExit(78)
    args.inputs.write_text(json.dumps(inputs, sort_keys=True, indent=2) + '\n')


if __name__ == '__main__':
    main()

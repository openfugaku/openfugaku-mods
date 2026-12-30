#!/usr/bin/env python3
"""Write fm_stock_menu_xp4_facts.h for an X-Processor 4 body's stock menu.

Reads the target's checked `menu_layout`, the firmware's `ui_mode`/`ui_modes`
facts, and the captured `menu-tree.generated.json` (resolved through
`tools.firmware_registry`). Any missing, non-XP4, or inconsistent input is a
target-input refusal (exit 78) with no cross-body fallback.

Run by the build as `generate.py --out OUT --target TARGET --inputs RECEIPT`
(decomp/tools/modassets.py, "generate").
"""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[4]

from tools import firmware_registry as registry  # noqa: E402
from tools import stock_facts


class StockInputError(ValueError):
    """The target lacks a required, positively located input (exit 78)."""


MODES = ('rec', 'play', 'setup_rec', 'setup_play')
REQUIRED_HEADER_FIELDS = {
    'index': (0, 'u16'),
    'kind': (2, 'u8'),
    'flags': (3, 'u8'),
    'property': (4, 'u16'),
    'rows_per_page': (8, 'u32'),
    'parent': (16, 'u32'),
    'rows': (20, 'rows'),
    'resources': (24, 'resources'),
    'id': (28, 'u32'),
}

REQUIRED_TABS = {
    'rec': 'I.Q.',
    'setup': 'SET UP',
    'playback': 'PLAYBACK',
}
OPTIONAL_TABS = {
    'movie': 'MOVIE',
}

# Top-level tab places (depth 0): place name -> tab title in menu-tree capture.
TAB_PLACES = (
    ('SHOOTING', 'SHOOTING'),
    ('SETUP', 'SET UP'),
    ('PLAYBACK', 'PLAYBACK'),
    ('AF_MF', 'AF/MF'),
    ('MOVIE', 'MOVIE'),
    ('MY_MENU', 'MY MENU'),
)

# Row/page places (depth 1..3): place name -> candidate (tab, path_labels).
# When multiple variants exist across XP4 bodies, at most one may match; zero
# matches omits the place cleanly.
PLACE_CANDIDATES = (
    ('SCREEN_SETUP', (('SET UP', ('SCREEN SET-UP',)),)),
    ('SAVE_DATA', (('SET UP', ('SAVE DATA SET-UP',)),)),
    ('POWER_MANAGEMENT', (('SET UP', ('POWER MANAGEMENT',)),)),
    ('BUTTON_DIAL', (('SET UP', ('BUTTON/DIAL SETTING',)),)),
    ('EDIT_CUSTOM_SETTING', (('I.Q.', ('EDIT/SAVE CUSTOM SETTING',)),)),
    ('SELECT_CUSTOM_SETTING', (('I.Q.', ('SELECT CUSTOM SETTING',)),)),
    ('RAW_CONVERSION', (('PLAYBACK', ('RAW CONVERSION',)),)),
    ('SHOOTING_FILM_SIMULATION', (('I.Q.', ('FILM SIMULATION',)),)),
    ('HIGHLIGHT_TONE', (('I.Q.', ('HIGHLIGHT TONE',)),)),
    ('SHADOW_TONE', (('I.Q.', ('SHADOW TONE',)),)),
    ('NOISE_REDUCTION', (('I.Q.', ('NOISE REDUCTION',)), ('I.Q.', ('HIGH ISO NR',)))),
    ('DYNAMIC_RANGE', (('I.Q.', ('DYNAMIC RANGE',)),)),
    ('FILM_SIMULATION_BKT', (
        ('SHOOTING', ('FILM SIMULATION BKT',)),
        ('SHOOTING', ('DRIVE SETTING', 'BKT SETTING', 'FILM SIMULATION BKT')),
    )),
    ('IMAGE_SIZE', (('I.Q.', ('IMAGE SIZE',)),)),
    ('IMAGE_QUALITY', (('I.Q.', ('IMAGE QUALITY',)),)),
    ('LONG_EXPOSURE_NR', (('I.Q.', ('LONG EXPOSURE NR',)),)),
    ('PHOTOMETRY', (('SHOOTING', ('PHOTOMETRY',)),)),
    ('WHITE_BALANCE', (('I.Q.', ('WHITE BALANCE',)),)),
    ('COLOR', (('I.Q.', ('COLOR',)),)),
    ('SHARPNESS', (('I.Q.', ('SHARPNESS',)),)),
    ('MF_ASSIST', (('AF/MF', ('MF ASSIST',)),)),
    ('INTERLOCK_SPOT_AE_FOCUS_AREA', (('AF/MF', ('INTERLOCK SPOT AE & FOCUS AREA',)),)),
    ('TOUCH_SCREEN_MODE', (('AF/MF', ('TOUCH SCREEN MODE',)),)),
    ('SELF_TIMER', (('SHOOTING', ('SELF-TIMER',)),)),
    ('SHUTTER_TYPE', (('SHOOTING', ('SHUTTER TYPE',)),)),
    ('INTERVAL_TIMER_SHOOTING', (('SHOOTING', ('INTERVAL TIMER SHOOTING',)),)),
    ('WIRELESS_COMMUNICATION', (('SHOOTING', ('WIRELESS COMMUNICATION',)),)),
    ('FLASH_SETUP', (('FLASH', ('FLASH FUNCTION SETTING',)),)),
    ('AE_AF_LOCK_MODE', (('SET UP', ('BUTTON/DIAL SETTING', 'AE/AF-LOCK MODE')),)),
    ('MOUNT_ADAPTOR_SETTING', (
        ('I.Q.', ('MOUNT ADAPTOR SETTING',)),
        ('SHOOTING', ('MOUNT ADAPTOR SETTING',)),
    )),
    ('LENS_MODULATION_OPTIMIZER', (('I.Q.', ('LENS MODULATION OPTIMIZER',)),)),
    ('IS_MODE', (('SHOOTING', ('IS MODE',)),)),
    ('SHOOT_WITHOUT_LENS', (('SET UP', ('BUTTON/DIAL SETTING', 'SHOOT WITHOUT LENS')),)),
    ('APERTURE_SETTING', (('SET UP', ('BUTTON/DIAL SETTING', 'APERTURE SETTING')),)),
)

# Stock-only lists whose child tables hold rows (so leaf command lists like
# FORMAT/RESET cannot be distinguished from ordinary choice pickers by table
# layout alone): (name, ((tab, path_labels), ...), required).
STOCK_ONLY_LIST_CANDIDATES = (
    ('FORMAT', (('SET UP', ('USER SETTING', 'FORMAT')),), True),
    ('RESET', (('SET UP', ('USER SETTING', 'RESET')),), True),
    ('FACE_DETECTION', (('AF/MF', ('FACE/EYE DETECTION SETTING',)),), True),
    ('MOVIE_FACE_DETECTION', (('MOVIE', ('FACE/EYE DETECTION SETTING',)),), False),
    ('AF_RANGE_LIMITER', (('AF/MF', ('AF RANGE LIMITER',)),), True),
)

MAX_DEPTH = 3


def _number(value):
    if isinstance(value, bool):
        return None
    if isinstance(value, int):
        return value
    if isinstance(value, str):
        try:
            return int(value, 0)
        except ValueError:
            return None
    return None


def _validate_layout(target, firmware_id):
    block = target.get('menu_layout')
    if not isinstance(block, dict):
        raise StockInputError(f'{firmware_id}: target has no menu_layout block')
    header = block.get('table_header')
    if not isinstance(header, dict) or _number(header.get('size')) != 0x20:
        raise StockInputError(f'{firmware_id}: menu_layout.table_header is not 0x20 bytes')
    fields = header.get('fields')
    if not isinstance(fields, list):
        raise StockInputError(f'{firmware_id}: menu_layout.table_header lacks fields')
    by_name = {}
    for field in fields:
        if isinstance(field, dict) and 'name' in field:
            by_name[field['name']] = (_number(field.get('offset')), field.get('type'))
    for name, expected in REQUIRED_HEADER_FIELDS.items():
        if by_name.get(name) != expected:
            raise StockInputError(
                f'{firmware_id}: menu_layout.table_header field {name} is {by_name.get(name)}, expected {expected}'
            )
    keys = block.get('key_list')
    if not isinstance(keys, dict):
        raise StockInputError(f'{firmware_id}: menu_layout lacks key_list')
    key_list = _number(keys.get('address'))
    key_bytes = _number(keys.get('key_bytes'))
    stride = _number(keys.get('stride'))
    if type(key_list) is not int or key_bytes != 2 or stride != 8:
        raise StockInputError(f'{firmware_id}: menu_layout.key_list is not u16-key stride-8 records')
    table_array = _number(block.get('table_array'))
    row_end = _number(block.get('row_end'))
    if type(table_array) is not int or type(row_end) is not int:
        raise StockInputError(f'{firmware_id}: menu_layout lacks table_array or row_end')
    return {
        'key_list': key_list,
        'table_array': table_array,
        'row_end': row_end,
    }


def _collect_tabs(tree, firmware_id):
    raw_tabs = tree.get('tabs')
    if not isinstance(raw_tabs, list) or not raw_tabs:
        raise StockInputError(f'{firmware_id}: captured menu tree lacks tabs')
    by_title = {}
    ordered = []
    for item in raw_tabs:
        if not isinstance(item, dict) or item.get('index') is None:
            continue
        title = item.get('tab')
        key = item.get('tab_key')
        if not isinstance(title, str) or type(key) is not int or key < 0:
            raise StockInputError(f'{firmware_id}: captured tab entry is malformed: {item!r}')
        if title in by_title:
            if by_title[title] != key:
                raise StockInputError(f'{firmware_id}: tab {title!r} has conflicting keys')
            continue
        by_title[title] = key
        ordered.append((title, key))
    for role, title in REQUIRED_TABS.items():
        if title not in by_title:
            raise StockInputError(f'{firmware_id}: captured menu tree lacks required tab {title!r} ({role})')
    return ordered, by_title


def _derive_page_kinds(nodes, firmware_id):
    page_counts = Counter()
    editor_counts = Counter()
    for node in nodes:
        if not isinstance(node, dict) or not node.get('child_has_rows'):
            continue
        kind = node.get('table_kind')
        if type(kind) is not int or not 0 <= kind < 31:
            continue
        action = node.get('ok_action')
        if action == 'page':
            page_counts[kind] += 1
        elif action in ('editor', 'field-group'):
            editor_counts[kind] += 1
    if not page_counts:
        raise StockInputError(f'{firmware_id}: captured menu tree has no page table kinds')
    primary_page = max(sorted(page_counts), key=lambda k: page_counts[k])
    mask = 1 << primary_page
    if editor_counts:
        primary_editor = max(sorted(editor_counts), key=lambda k: editor_counts[k])
        mask |= 1 << primary_editor
    return mask


def _resolve_places(nodes, tabs_by_title, firmware_id):
    by_path = {}
    for node in nodes:
        if not isinstance(node, dict):
            continue
        tab = node.get('tab')
        labels = node.get('path_labels')
        row_key = node.get('row_key')
        if not isinstance(tab, str) or not isinstance(labels, list) or type(row_key) is not int:
            continue
        by_path.setdefault((tab, tuple(labels)), []).append(node)

    entries = []
    for place_name, tab_title in TAB_PLACES:
        if tab_title in tabs_by_title:
            entries.append((place_name, tabs_by_title[tab_title], 0, ()))

    for place_name, candidates in PLACE_CANDIDATES:
        matched = []
        for tab_title, labels in candidates:
            if (tab_title, labels) in by_path:
                matched.append((tab_title, labels, by_path[(tab_title, labels)]))
        if not matched:
            continue
        if len(matched) > 1:
            raise StockInputError(f'{firmware_id}: place {place_name} matches multiple candidates')
        tab_title, labels, found_nodes = matched[0]
        if len(found_nodes) != 1:
            raise StockInputError(f'{firmware_id}: place {place_name} is ambiguous at {tab_title}/{labels}')
        if len(labels) > MAX_DEPTH:
            raise StockInputError(f'{firmware_id}: place {place_name} exceeds depth {MAX_DEPTH}')
        tab_key = tabs_by_title.get(tab_title)
        if tab_key is None:
            raise StockInputError(f'{firmware_id}: place {place_name} references unknown tab {tab_title!r}')
        keys = []
        for depth in range(1, len(labels) + 1):
            prefix_nodes = by_path.get((tab_title, labels[:depth]), [])
            if len(prefix_nodes) != 1:
                raise StockInputError(
                    f'{firmware_id}: place {place_name} lacks unique prefix key at {tab_title}/{labels[:depth]}'
                )
            keys.append(prefix_nodes[0]['row_key'])
        entries.append((place_name, tab_key, len(keys), tuple(keys)))
    return entries


def _resolve_stock_only_properties(nodes, firmware_id):
    by_path = {}
    for node in nodes:
        if not isinstance(node, dict):
            continue
        tab = node.get('tab')
        labels = node.get('path_labels')
        if not isinstance(tab, str) or not isinstance(labels, list):
            continue
        by_path.setdefault((tab, tuple(labels)), []).append(node)

    properties = []
    seen = set()
    for name, candidates, required in STOCK_ONLY_LIST_CANDIDATES:
        matched = []
        for tab_title, labels in candidates:
            if (tab_title, labels) in by_path:
                matched.append((tab_title, labels, by_path[(tab_title, labels)]))
        if len(matched) > 1:
            raise StockInputError(f'{firmware_id}: stock-only list {name} matches multiple candidates')
        if not matched:
            if required:
                raise StockInputError(f'{firmware_id}: captured menu tree lacks required stock-only list {name}')
            continue
        tab_title, labels, found_nodes = matched[0]
        if len(found_nodes) != 1:
            raise StockInputError(f'{firmware_id}: stock-only list {name} is ambiguous at {tab_title}/{labels}')
        node = found_nodes[0]
        if node.get('child_has_rows') is not True:
            raise StockInputError(f'{firmware_id}: stock-only list {name} does not open a table with rows')
        prop = node.get('property')
        if type(prop) is not int or prop <= 0:
            raise StockInputError(f'{firmware_id}: stock-only list {name} lacks a positive integer property')
        if prop not in seen:
            seen.add(prop)
            properties.append(prop)
    if not properties:
        raise StockInputError(f'{firmware_id}: no stock-only list properties resolved')
    return properties


def generate(out, firmware_id, *, target_path=None):
    try:
        entry = registry.load(firmware_id)
    except Exception as error:
        raise StockInputError(f'{firmware_id}: firmware is not registered ({error})') from error
    processor = (entry.get('generation') or {}).get('processor')
    if processor != 'X-Processor 4':
        raise StockInputError(f'{firmware_id}: processor is {processor!r}, expected X-Processor 4')

    inputs = {}

    def read_json(path):
        data = path.read_bytes()
        rel = path.resolve()
        try:
            key = str(rel.relative_to(ROOT))
        except ValueError:
            key = str(path)
        inputs[key] = sha256(data).hexdigest()
        return json.loads(data)

    resolved_target = Path(target_path) if target_path is not None else ROOT / 'decomp/mods/targets' / f'{firmware_id}.json'
    fact_path = stock_facts.firmware_file(entry, 'facts.json')
    tree_path = (stock_facts.firmware_file(entry, registry.path(entry, 'menu_tree').name)
                 if 'menu_tree' in entry.get('paths', {}) else None)
    for path, what in (
        (resolved_target, 'target manifest'),
        (fact_path, 'facts document'),
        (tree_path, 'captured menu tree'),
    ):
        if path is None or not path.is_file():
            raise StockInputError(f'{firmware_id}: no {what}')

    target = read_json(resolved_target)
    if target.get('firmware') != firmware_id or target.get('firmware_sha256') != entry['source']['sha256']:
        raise StockInputError(f'{firmware_id}: target identity differs from registered firmware')

    document = read_json(fact_path)
    if (document.get('firmware_id') != firmware_id
            or document.get('firmware_sha256') != entry['source']['sha256']):
        raise StockInputError(f'{firmware_id}: facts document identity differs from registered firmware')

    tree = read_json(tree_path)
    if tree.get('firmware') != firmware_id:
        raise StockInputError(f'{firmware_id}: captured menu tree identity differs')
    nodes = tree.get('nodes')
    if not isinstance(nodes, list) or not nodes:
        raise StockInputError(f'{firmware_id}: captured menu tree lacks nodes')

    facts = document.get('facts')

    def fact_value(name):
        item = facts.get(name) if isinstance(facts, dict) else None
        if not isinstance(item, dict) or item.get('value') is None:
            raise StockInputError(f'{firmware_id}: no {name} fact')
        return item['value']

    ui_mode = fact_value('ui_mode')
    if type(ui_mode) is not int:
        raise StockInputError(f'{firmware_id}: ui_mode fact is not an integer')
    ui_modes = fact_value('ui_modes')
    if (not isinstance(ui_modes, dict)
            or any(name not in ui_modes or type(ui_modes[name]) is not int for name in MODES)):
        raise StockInputError(f'{firmware_id}: ui_modes lacks integer rec, play, setup_rec or setup_play')

    menu = _validate_layout(target, firmware_id)
    _, tabs_by_title = _collect_tabs(tree, firmware_id)
    page_kinds = _derive_page_kinds(nodes, firmware_id)
    stock_only_props = _resolve_stock_only_properties(nodes, firmware_id)
    places = _resolve_places(nodes, tabs_by_title, firmware_id)

    movie_key = tabs_by_title.get(OPTIONAL_TABS['movie'])
    lines = [
        f'/* Generated by generate.py for {firmware_id} from its target menu_layout, facts and captured menu tree. */',
        '#ifndef FM_STOCK_MENU_XP4_FACTS_H',
        '#define FM_STOCK_MENU_XP4_FACTS_H',
        '',
        '#define FM_STOCK_MENU_XP4_NO_KEY 0xffffffffu',
        f'#define FM_STOCK_MENU_XP4_ROW_END {menu["row_end"]:#x}u',
        f'#define FM_STOCK_MENU_XP4_KEY_LIST {menu["key_list"]:#x}u',
        f'#define FM_STOCK_MENU_XP4_TABLE_ARRAY {menu["table_array"]:#x}u',
        f'#define FM_STOCK_MENU_XP4_MODE_ADDRESS {ui_mode:#x}u',
    ]
    for name in MODES:
        lines.append(f'#define FM_STOCK_MENU_XP4_MODE_{name.upper()} {ui_modes[name]}u')
    lines += [
        '',
        f'#define FM_STOCK_MENU_XP4_REC_TAB_KEY {tabs_by_title[REQUIRED_TABS["rec"]]:#x}u',
        f'#define FM_STOCK_MENU_XP4_SETUP_TAB_KEY {tabs_by_title[REQUIRED_TABS["setup"]]:#x}u',
        f'#define FM_STOCK_MENU_XP4_PLAYBACK_TAB_KEY {tabs_by_title[REQUIRED_TABS["playback"]]:#x}u',
        (f'#define FM_STOCK_MENU_XP4_MOVIE_TAB_KEY {movie_key:#x}u'
         if movie_key is not None else
         '#define FM_STOCK_MENU_XP4_MOVIE_TAB_KEY FM_STOCK_MENU_XP4_NO_KEY'),
        '',
        '/* Bitmask of menu_table.kind values that identify pages and field editors on this body. */',
        f'#define FM_STOCK_MENU_XP4_PAGE_KINDS {page_kinds:#x}u',
        '',
        '/* Child table properties of lists only stock\'s menu can run: X(property). */',
        '#define FM_STOCK_MENU_XP4_STOCK_ONLY_PROPERTIES(X) \\',
    ]
    lines.append(' \\\n'.join(f'    X({prop:#x}u)' for prop in stock_only_props))
    lines += [
        '',
        '/* Named places: X(place, tab_key, depth, k0, k1, k2). */',
        '#define FM_STOCK_MENU_XP4_PLACES(X) \\',
    ]
    place_lines = []
    for place_name, tab_key, depth, keys in places:
        padded = [f'{k:#x}u' for k in keys] + ['FM_STOCK_MENU_XP4_NO_KEY'] * (MAX_DEPTH - len(keys))
        place_lines.append(
            f'    X(FM_STOCK_MENU_PLACE_{place_name}, {tab_key:#x}u, {depth}u, '
            + ', '.join(padded) + ')'
        )
    lines.append(' \\\n'.join(place_lines))
    lines += ['', '#endif', '']

    out.mkdir(parents=True, exist_ok=True)
    (out / 'fm_stock_menu_xp4_facts.h').write_text('\n'.join(lines))
    return inputs


def main(argv=None):
    parser = argparse.ArgumentParser()
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--inputs', type=Path, required=True)
    args = parser.parse_args(argv)
    target = json.loads(args.target.read_text())
    firmware_id = target.get('firmware')
    try:
        if not isinstance(firmware_id, str) or not firmware_id:
            raise StockInputError('target manifest lacks firmware id')
        try:
            entry = registry.load(firmware_id)
        except Exception as error:
            raise StockInputError(f'{firmware_id}: firmware is not registered ({error})') from error
        if entry['source']['sha256'] != target.get('firmware_sha256'):
            raise StockInputError(f'{firmware_id}: asset target identity differs from registered firmware')
        inputs = generate(args.out, firmware_id, target_path=args.target)
    except StockInputError as error:
        sys.stderr.write(json.dumps(dict(kind='target-input', message=str(error))))
        raise SystemExit(78)
    args.inputs.write_text(json.dumps(inputs, sort_keys=True, indent=2) + '\n')


if __name__ == '__main__':
    main()

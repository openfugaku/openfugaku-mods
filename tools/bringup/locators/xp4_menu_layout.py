"""The `menu_layout` block of a generated X-Processor 4 mod target, from located menu tables.

`lib/menu/xpp-layout/generate.py` reads this block. Its parts are of two kinds:

* Located on each body: the table pointer array and its checked 0x20-byte
  headers and row-end key (`xp4_menu_tables.tables`), the key list
  `menu_table_by_key` reads (the one run of 8-byte key/table records, ended by
  a zero table, that keys both tables generate.py looks up: the Fn chooser and
  the SET-UP save page), and the IMAGE SIZE row of
  the Fn and Q value lists (the row with that list's IMAGE SIZE key).
* The XP4 template: the header field names and types, the engine's role
  table names, target symbol names and list heads, and lib/menu's own
  default declaration bounds, text words and object types. A hand-reviewed
  target can reserve more menu entries for its mod set in `menu_layout.capacity`.
  The locator checks each role table on the body; generate.py checks the symbols.

Run with ``python -m tools.bringup.locators.xp4_menu_layout FIRMWARE``. Static
inspection only; nothing here executes guest code.
"""
import json
import struct
import sys

import numpy as np

from tools import firmware_registry as registry

from . import xp4_menu_tables as menu_tables

LOCATOR = 'xp4_menu_layout'
TABLE_HEADER = dict(size='0x20', fields=[
    dict(name='index', offset=0, type='u16'), dict(name='kind', offset=2, type='u8'),
    dict(name='flags', offset=3, type='u8'), dict(name='property', offset=4, type='u16'),
    dict(name='reserved', offset=6, type='u16'), dict(name='rows_per_page', offset=8, type='u32'),
    dict(name='zero', offset=12, type='u32'), dict(name='parent', offset=16, type='u32'),
    dict(name='rows', offset=20, type='rows'), dict(name='resources', offset=24, type='resources'),
    dict(name='id', offset=28, type='u32')])
# lib/menu/xpp's policy and library constants (see the reviewed X-T3 5.11 block's evidence).
DECLARATION_BOUNDS = dict(entries=30, values=16)
# Reviewed lib/menu/xpp reservations of the bodies whose whole target is generated; the locator's block and
# mod_target's XPP_MENU_* defines both come from here. lib/menu/xpp/tests/test_capacity_facts.py checks each one
# against its body's stock image.
DECLARED_CAPACITY = {
    'xt4-212': dict(
        entries=120, values=64, value_pool=384, pages=24, page_rows=48, entry_property='0x7101',
        entry_quick_id='0x7220', entry_setup_id='0x7221', fn_q_key_max='0xfe', entry_item='0x7e80',
        page_id='0x7600', custom_save_id='0x7f80', stock_table_id_max='0x4c9',
        evidence=('The X-S10 3.11 identities (xs10-311.json capacity) with more pages and longer lists, checked against the '
                  'X-T4 2.12 image by lib/menu/xpp/tests/test_capacity_facts.py. A test card of 46 mods needs 89 items, '
                  '13 pages and 305 choices, and BACKGROUND COLOR lists 50; past a bound lib/menu refuses every mod row '
                  'at the first preparation and shows the stock lists. Static firmware bytes; Fn values above 0x7f are '
                  'not camera-tested on this body.')),
}
# The capacity keys that lib/menu/xpp/menu_entries.c reads as target macros.
CAPACITY_MACROS = dict(
    XPP_MENU_PAGES_MAX='pages', XPP_MENU_VALUE_POOL='value_pool', XPP_MENU_PAGE_ROWS='page_rows',
    XPP_MENU_ENTRY_PROPERTY='entry_property', XPP_MENU_ENTRY_QUICK_ID='entry_quick_id',
    XPP_MENU_ENTRY_SETUP_ID='entry_setup_id', XPP_MENU_ENTRY_KEY='fn_q_key_max',
    XPP_MENU_ENTRY_ITEM='entry_item', XPP_MENU_PAGE_ID='page_id')
TEXT_WORDS = dict(label_tag='0xfe800000', label_tag_mask='0xff800000', declared_bias='0xfe000000')
OBJECT_TYPES = dict(message='0x10', text='0xd', icon='0x8')
STOCK_TABLES = dict(chooser='UIMENUCOM_FUNCTION_PXL_TBL', quick='UIMENUCOM_QUICKMENU_PIXEL_TBL',
                    setup_option='UIMENUCOM_SETUP_FRAME_NO_MEM_TBL', image_option='UIMENUCOM_RECMENU_PIXEL_TBL')
UI_INFO = dict(fn_index=dict(symbol='ui_info_fn_index'), quick_slot=dict(symbol='ui_info_quick_slot'))
# What a body's block names besides. X-T4 2.12 quick_tile: the word stock's getter of the Q function list's property
# adds to the set's first slot property (setp_effective_get 0x0205db58, cases 0x30a and 0x332); its applier uses the
# quick_slot byte.
DECLARED_UI_INFO = {'xt4-212': dict(quick_tile=dict(symbol='ui_info_quick_tile'))}
LIST_HEADS = dict(buttons='setup_button_table')
# The list heads a body's block names besides. X-T4 2.12 screen: SET UP > SCREEN SET-UP, for lib/menu's list of that name
# (mod_target.py XT4_SCREEN_ROWS).
DECLARED_LIST_HEADS = {'xt4-212': dict(screen='setup_show_table')}
# Stock lists mod rows may join, on the bodies whose target turns them on: SHOOTING SETTING with XPP_MENU_SHOOTING.
# label_word is the word of a row's resource record that holds its caption.
SECTION_LISTS = {'xt4-212': dict(shooting=dict(table='UIMENUCOM_RECMENU_REC_TBL', label_word=1))}
# The Fn and Q value lists, by table name, with the IMAGE SIZE row key and the icon word of a
# row's resource record (generate.py ICON_WORDS). Keys 0xd and 6 are row 0 on X-T3 5.11 and
# X-T30 2.01, where the reviewed targets checked the IMAGE SIZE pictogram.
IMAGE_SIZE_ROWS = dict(fn=('UIMENUCOM_SETUP_FUNC_SET_TBL', 0xd, 1),
                       quick=('UIMENUCOM_RECMENU_QMENU_SELECT1_TBL', 6, 4))
# The tables generate.py looks a key up for (key_of): the Fn chooser and the SET-UP save page.
KEYED_TABLES = (STOCK_TABLES['chooser'], 'UIMENUCOM_SETUP_SAVE_TBL')
KEY_BYTES = 2
KEY_STRIDE = 8
RESOURCE_BYTES = 0x30


def key_lists(corpus, found):
    """Every run of 8-byte (key, table header) records ended by a zero table: {address: {table: key}}."""
    headers = np.fromiter(found['by_address'], dtype=np.uint32)
    runs = {}
    for base, data in corpus.regions:
        words = np.frombuffer(data[:len(data) // 4 * 4], dtype='<u4')
        hits = np.nonzero(np.isin(words, headers))[0]
        start = previous = None
        for index in [*hits, None]:
            if index is not None and previous is not None and index == previous + 2:
                previous = index
                continue
            if start is not None and start >= 1 and previous + 2 < len(words) and words[previous + 2] == 0:
                keys = words[start - 1:previous + 1:2]
                tables = words[start:previous + 2:2]
                if (keys < 1 << (8 * KEY_BYTES)).all():
                    runs[base + 4 * (start - 1)] = {int(t): int(k) for k, t in zip(keys, tables)}
            start = previous = index
    return runs


def key_list(corpus, found):
    """The one key list that keys both looked-up tables."""
    wanted = set()
    for name in KEYED_TABLES:
        if menu_tables.PREFIX + name not in found['names']:
            raise ValueError(f'{corpus.entry["id"]} has no {menu_tables.PREFIX}{name}')
        wanted.add(found['nodes'][found['names'][menu_tables.PREFIX + name]]['address'])
    covering = sorted(address for address, keys in key_lists(corpus, found).items() if wanted <= keys.keys())
    if len(covering) != 1:
        raise ValueError(f'{len(covering)} key lists key both ' + ' and '.join(KEYED_TABLES))
    return covering[0]


def image_size_rows(corpus, found):
    """{fn, quick: row index} and each row's icon word, by the lists' IMAGE SIZE keys."""
    rows, icons = {}, {}
    for role, (name, key, word) in IMAGE_SIZE_ROWS.items():
        node = found['nodes'][found['names'][menu_tables.PREFIX + name]]
        listed = menu_tables._rows(corpus, node['rows'])
        if listed is None:
            raise ValueError(f'{name} rows have no terminator')
        matches = [index for index, (row_key, _) in enumerate(listed) if row_key == key]
        if len(matches) != 1:
            raise ValueError(f'{name} has {len(matches)} rows with key {key:#x}')
        icon = struct.unpack('<I', corpus.read(node['resources'] + RESOURCE_BYTES * matches[0] + 4 * word, 4))[0]
        if icon >> 24 != 0xff:
            raise ValueError(f'{name} row {matches[0]} word {word} is {icon:#x}, not an icon ID')
        rows[role], icons[role] = matches[0], icon
    return rows, icons


def reviewed_capacity(path):
    """Read only the mod author's reservation. A generated target is never a policy input."""
    if not path.is_file():
        return None
    target = json.loads(path.read_text())
    if target.get('generated_by'):
        return None
    return target.get('menu_layout', {}).get('capacity')


def capacity_defines(firmware_id):
    """A declared reservation as target defines, with the check that fails a build over its bounds."""
    capacity = DECLARED_CAPACITY[firmware_id]
    number = lambda value: value if isinstance(value, int) else int(value, 0)
    return dict(XPP_MENU_CAPACITY_CHECK='0x1',
                **{macro: hex(number(capacity[key])) for macro, key in CAPACITY_MACROS.items()})


def locate(corpus):
    """The menu_layout block and the evidence behind its located parts."""
    found = menu_tables.tables(corpus)
    for name in STOCK_TABLES.values():
        if menu_tables.PREFIX + name not in found['names']:
            raise ValueError(f'{corpus.entry["id"]} has no {menu_tables.PREFIX}{name}')
    keys = key_list(corpus, found)
    rows, icons = image_size_rows(corpus, found)
    count = len(key_lists(corpus, found)[keys])
    capacity = DECLARED_CAPACITY.get(corpus.entry['id']) or reviewed_capacity(
        registry.ROOT / 'decomp/mods/targets' / f'{corpus.entry["id"]}.json')
    bounds = dict(DECLARATION_BOUNDS, evidence='lib/menu/xpp engine policy (XP4 template).')
    if capacity is not None:
        bounds = dict(entries=capacity['entries'], values=capacity['values'],
                      evidence='Declaration limits from the reviewed menu_layout.capacity reservation.')
    sections = SECTION_LISTS.get(corpus.entry['id'])
    stock_table_ids = (
        {name: found['names'][menu_tables.PREFIX + name] for name in STOCK_TABLES.values()}
        if len(found['names']) < found['count'] else None
    )
    block = dict(
        table_header=dict(TABLE_HEADER, fields=[dict(field) for field in TABLE_HEADER['fields']]),
        row_end=hex(menu_tables.END_KEY),
        image_size_rows=dict(rows, evidence=(
            f"{IMAGE_SIZE_ROWS['fn'][0]} row {rows['fn']} (key {IMAGE_SIZE_ROWS['fn'][1]:#x}) icon "
            f"{icons['fn']:#x}; {IMAGE_SIZE_ROWS['quick'][0]} row {rows['quick']} (key "
            f"{IMAGE_SIZE_ROWS['quick'][1]:#x}) icon {icons['quick']:#x}. Identified by the row key.")),
        declaration_bounds=bounds,
        **({'capacity': capacity} if capacity is not None else {}),
        text_words=dict(TEXT_WORDS, evidence='lib/menu/xpp text word encoding (XP4 template).'),
        evidence=(f"{found['count']} table headers at {found['array']:#x}, each repeating its index at +0x1c, "
                  f'checked by {menu_tables.LOCATOR}; key list {keys:#x} keys {count} tables, '
                  + ' and '.join(KEYED_TABLES) + ' among them.'),
        ui_info={key: dict(value) for key, value in
                 {**UI_INFO, **DECLARED_UI_INFO.get(corpus.entry['id'], {})}.items()},
        table_array=hex(found['array']),
        key_list=dict(address=hex(keys), key_bytes=KEY_BYTES, stride=KEY_STRIDE),
        stock_tables=dict(STOCK_TABLES),
        **({'stock_table_ids': stock_table_ids} if stock_table_ids is not None else {}),
        list_heads={**LIST_HEADS, **DECLARED_LIST_HEADS.get(corpus.entry['id'], {})},
        **({'section_lists': {role: dict(spec) for role, spec in sections.items()}} if sections else {}),
        object_types=dict(OBJECT_TYPES, evidence='lib/menu/xpp object type defaults (XP4 template).'))
    return block


def main(argv=None):
    from .corpus import CommittedFamilies, Corpus
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) != 1:
        raise SystemExit('usage: python -m tools.bringup.locators.xp4_menu_layout FIRMWARE')
    registry.load(argv[0])
    print(json.dumps(locate(Corpus(argv[0], families=CommittedFamilies())), indent=2))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

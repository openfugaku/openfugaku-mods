"""Stock settings an X-Processor 4 image adds options to, as walkthrough inventory items.

On an EXR II body the compiler records these settings (decomp/tools/mod_menu_native.py) and the build's menu manifest
lists each with its `native` keys. An X-Processor 4 image declares the options it adds to lib/menu-stock-choices
(XPP_MENU_STOCK_ROWS), stock's own options are in the body's captured menu tree (`paths.menu_tree`), and Focalized UI
names the row by its shared place (lib/stock-menu), whose number is its menu id on every body. These items join the
three, in the `native` shape the hero evidence reads (heroes.py); `anchor` names the shared place.

An option's key is the one the menu publishes: a row of a stock group (ACROS's filters) is FM_STOCK_ACTION_NESTED_KEY.
Availability on one card cannot shrink the options: every declared key counts, offered or not."""
import json
import re
import struct

from tools import firmware_registry, stock_facts

PROVIDER = 'decomp/mods/lib/menu-provider-stock/xp4/bodies/{}.json'
PLACES = 'decomp/mods/lib/stock-menu/include/fm_stock_menu.h'
OWNER = 'lib-menu-stock-choices'
ROWS_BOUNDS = ('__xpp_stock_rows_start', '__xpp_stock_rows_end')
# struct xpp_menu_stock_rows: binding, first_key, key_count, likes, labels, refresh, hidden.
ROWS = struct.Struct('<7I')
LIST_HEADERS = 24               # struct xpp_stock_list.headers, null-terminated
FIRST_PLACE_ID = 0x100          # FM_ID_ANCHOR_FIRST: place 1
NESTED = 0x40000000             # FM_STOCK_ACTION_NESTED_KEY


def nested_key(group, key):
    return NESTED | (group & 0x3fff) << 16 | key & 0xffff


def place_ids():
    """Shared place name -> its menu id (enum FM_StockMenuPlace, whose order is the id space's)."""
    source = re.sub(r'/\*.*?\*/', '', (firmware_registry.ROOT / PLACES).read_text(), flags=re.S)
    body = re.search(r'enum FM_StockMenuPlace \{(.*?)\};', source, re.S).group(1)
    names = [name.split('=')[0].strip().removeprefix('FM_STOCK_MENU_PLACE_').lower()
             for name in body.split(',') if name.strip()]
    if names[0] != 'none' or names[-1] != 'count':
        raise ValueError('Unexpected shared stock menu places')
    return {name: FIRST_PLACE_ID + place - 1 for place, name in enumerate(names) if name not in ('none', 'count')}


def stock_keys(choices):
    """The published option keys of a captured value's choices, in stock's order."""
    return [choice['key'] if 'parent_key' not in choice else nested_key(choice['parent_key'], choice['key'])
            for choice in choices]


def rows_by_property(tree, anchors):
    """Setting property -> (anchor, captured row) of the body's named value rows."""
    found = {}
    for anchor, (tab, *labels) in anchors.items():
        rows = [node for node in tree['nodes'] if node.get('tab') == tab and node.get('path_labels') == labels]
        if len(rows) == 1 and rows[0].get('choices'):
            found[rows[0]['property']] = anchor, rows[0]
    return found


def added_choices(inventory):
    """The items of `inventory`'s image; none for a body or an image without these three."""
    target = inventory.manifest['target']
    provider = firmware_registry.ROOT / PROVIDER.format(target)
    if not provider.is_file() or not set(ROWS_BOUNDS) <= set(inventory.symbols):
        return []
    entry = firmware_registry.load(target)
    if not entry['paths'].get('menu_tree'):
        return []
    tree = json.loads(stock_facts.firmware_file(entry, firmware_registry.path(entry, 'menu_tree').name).read_text())
    known = rows_by_property(tree, json.loads(provider.read_text())['row_anchors'])
    ids, items = place_ids(), []
    start, end = (inventory.symbols[name] for name in ROWS_BOUNDS)
    names = {address: name for name, address in inventory.symbols.items() if inventory.symbol_sizes[name] == ROWS.size}
    for address in range(start, end, ROWS.size):
        binding, first, count, *_ = ROWS.unpack(inventory.read(address, ROWS.size))
        setting, lists = struct.unpack('<2I', inventory.read(binding, 8))
        if not count or setting not in known:
            continue  # rows a mod only hides, or a setting without a shared place
        anchor, row = known[setting]
        name, identity = names[address], OWNER + '/' + names[address]
        keys = tuple(stock_keys(row['choices']) + list(range(first, first + count)))
        if len(set(keys)) != len(keys):
            raise ValueError(f'{identity}: an added option reuses a stock key')
        native = dict(owner=address, canonical=address, node=inventory.word(inventory.word(lists + LIST_HEADERS)),
                      setting=setting, surface_name='menu', parent=0, key=row['row_key'], keys=keys, values=keys,
                      capacity=len(keys), name=name, mod=OWNER, identity=identity)
        items.append(dict(address=address, name=name, mod=OWNER, identity=identity, kind='value', anchor=anchor,
                          menu_id=ids[anchor], label_text=row['label'], binding=0, parent=0, parent_item=0, label=0,
                          key=row['row_key'], page=0, open_page=0, event=0, input=0, activate=0, fn_action=0,
                          q_assignable=0, choice_capacity=len(keys), choice_count=len(keys), options=[], surfaces=[],
                          stock_node=native['node'], native=native))
    return items

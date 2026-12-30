"""X-T20, X-T3 and X-T30 menu capacity identities checked against the selected stock bytes."""
import hashlib
import json
import struct

import pytest

from tools import firmware_registry as registry
from tools import stock_facts

# These read firmware bytes in about a second. Without a timeout of its own the module would take
# this directory's half-hour emulator one, which marks a test slow, and PR CI skips slow tests.
pytestmark = pytest.mark.timeout(60)


def test_xt20_menu_capacity_identity_reservations(tmp_path):
    entry = registry.load('xt20-211')
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
    capacity = target['menu_layout']['capacity']
    number = lambda key: int(capacity[key], 0) if isinstance(capacity[key], str) else capacity[key]
    manifest = registry.mapped_manifest(entry)
    sections = [s for s in manifest['sections'] if s['name'].startswith(('stream-', 'section-7-'))]
    assert len(sections) == 5
    spans = [(s['address'], (registry.ROOT / s['file']).read_bytes()) for s in sections]
    assert all(hashlib.sha256(data).hexdigest() == s['sha256'] for s, (_, data) in zip(sections, spans))
    def read(address, size):
        for base, data in spans:
            if base <= address and address + size <= base + len(data):
                return data[address-base:address-base+size]
        raise AssertionError(hex(address))
    def word(address):
        return int.from_bytes(read(address, 4), 'little')
    def mapped(pointer):
        return any(base <= pointer < base + len(data) for base, data in spans)
    tables = (set(range(number('entry_quick_id'), number('entry_setup_id') + 2 * (number('entries') - 1) + 1)) |
              set(range(number('page_id'), number('page_id') + number('pages'))) |
              set(range(number('page_placeholder_id'), number('page_placeholder_id') + number('pages'))) |
              set(range(number('list_placeholder_id') + 1, number('list_placeholder_id') + 7)))
    properties = set(range(number('entry_property'), number('entry_property') + 2 * number('entries'), 2)) | {number('placeholder_property')}
    keys = (set(range(number('entry_item'), number('entry_item') + number('entries') + number('pages'))) |
            set(range(number('placeholder_item'), number('placeholder_item') + 32)))
    assert not (tables & properties or tables & keys or properties & keys)
    assert number('entries') == target['menu_layout']['declaration_bounds']['entries']
    reserved = tables | properties | keys
    literals, descriptors = [], []
    for base, data in spans:
        for offset, (value,) in enumerate(struct.iter_unpack('<I', data[:len(data)//4*4])):
            position = offset * 4
            if value in reserved:
                literals.append((hex(base + position), hex(value)))
            if position >= 24 and value in tables:
                _, page_size, zero, parent, rows, resources, _ = struct.unpack_from('<7I', data, position - 24)
                if zero == 0 and 0 < page_size <= 128 and mapped(rows) and mapped(resources) and (parent == 0 or mapped(parent)):
                    descriptors.append(('table-id', hex(base + position - 24)))
            if value >> 16 in properties and position + 28 <= len(data):
                _, page_size, zero, parent, rows, resources, _ = struct.unpack_from('<7I', data, position)
                if zero == 0 and 0 < page_size <= 128 and mapped(rows) and mapped(resources) and (parent == 0 or mapped(parent)):
                    descriptors.append(('property', hex(base + position)))
    assert not descriptors, descriptors
    graph = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']['menu_tree']['value']['nodes']
    assert len(graph) == 148
    for node in graph.values():
        assert node['table_id'] not in tables and node['setting'] not in properties
        assert not {word(node['children'] + 8 * i) for i in range(node['row_count'])} & keys
    # The engine gives values only above the highest stock one (menu_entries.c, ASSIGNABLE_MAX).
    header = (registry.ROOT / 'decomp/mods/targets/xt20-211.h').read_text()
    for macro, field in (('XPP_MENU_ENTRY_PROPERTY', 'entry_property'), ('XPP_MENU_ENTRY_QUICK_ID', 'entry_quick_id'),
                         ('XPP_MENU_ENTRY_SETUP_ID', 'entry_setup_id'), ('XPP_MENU_ENTRY_KEY', 'fn_q_key_max'),
                         ('XPP_MENU_STOCK_KEY_MAX', 'stock_fn_q_key_max'), ('XPP_MENU_ENTRY_ITEM', 'entry_item'),
                         ('XPP_MENU_PLACEHOLDER_ITEM', 'placeholder_item')):
        assert f'#define {macro} {capacity[field]}\n' in header, macro
    assert number('fn_q_key_max') <= 0xff
    stock_values = []
    for name in ('setup_func_set_rows', 'quick_menu_item_rows', 'quick_selectable_rows'):
        pointer = int(target['symbols'][name], 0)
        for index in range(128):
            key = word(pointer + 8 * index)
            if key == 0x7ffffffe:
                break
            if name == 'quick_selectable_rows':
                assert key not in keys, (name, key)
            else:
                stock_values.append(key)
        else:
            raise AssertionError('unterminated stock list: ' + name)
    assert max(stock_values) == number('stock_fn_q_key_max')
    # This extends the rooted inventory with plausible unrooted headers; it
    # cannot prove absence of a table synthesized by runtime code.
    (tmp_path / 'iq-id-scan.json').write_text(json.dumps(dict(literals=literals, colliding_descriptors=descriptors), indent=2))


def test_xt3_menu_capacity_identity_reservations():
    """X-T3 5.11: the reserved lib/menu identities against every stock menu table and the raw firmware words."""
    entry = registry.load('xt3-511')
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt3-511.json').read_text())
    capacity = target['menu_layout']['capacity']
    number = lambda key: int(capacity[key], 0) if isinstance(capacity[key], str) else capacity[key]
    assert number('entries') == target['menu_layout']['declaration_bounds']['entries']
    header = (registry.ROOT / 'decomp/mods/targets/xt3-511.h').read_text()
    for macro, key in (('XPP_MENU_PAGES_MAX', 'pages'), ('XPP_MENU_VALUE_POOL', 'value_pool'),
                       ('XPP_MENU_PAGE_ROWS', 'page_rows'), ('XPP_MENU_ENTRY_PROPERTY', 'entry_property'),
                       ('XPP_MENU_ENTRY_QUICK_ID', 'entry_quick_id'), ('XPP_MENU_ENTRY_SETUP_ID', 'entry_setup_id'),
                       ('XPP_MENU_ENTRY_KEY', 'fn_q_key_max'), ('XPP_MENU_ENTRY_ITEM', 'entry_item'),
                       ('XPP_MENU_PAGE_ID', 'page_id')):
        assert f'#define {macro} {capacity[key]}\n' in header, macro
    manifest = registry.mapped_manifest(entry)
    spans = [(s['address'], (registry.ROOT / s['file']).read_bytes()) for s in manifest['sections']]
    assert all(hashlib.sha256(data).hexdigest() == s['sha256'] for s, (_, data) in zip(manifest['sections'], spans))

    def word(address):
        for base, data in spans:
            if base <= address and address + 4 <= base + len(data):
                return int.from_bytes(data[address - base:address - base + 4], 'little')
        raise AssertionError(hex(address))

    def mapped(pointer):
        return any(base <= pointer < base + len(data) for base, data in spans)

    entries, pages = number('entries'), number('pages')
    tables = (set(range(number('entry_quick_id'), number('entry_setup_id') + 2 * (entries - 1) + 1)) |
              set(range(number('page_id'), number('page_id') + pages)) |
              set(range(number('custom_save_id'), number('custom_save_id') + entries)))
    properties = set(range(number('entry_property'), number('entry_property') + 2 * entries, 2)) | \
        set(range(number('page_id'), number('page_id') + pages))   # a page caption table's property
    keys = set(range(number('entry_item'), number('entry_item') + entries + pages))
    values = set(range(number('fn_q_key_max') - entries + 1, number('fn_q_key_max') + 1))
    assert not (tables - set(range(number('page_id'), number('page_id') + pages))) & properties
    assert not (tables & keys or properties & keys) and max(tables | keys | properties) < 0x8000
    assert number('fn_q_key_max') <= 0xff

    # Every stock table: the table array and what its rows reach.
    row_end = int(target['menu_layout']['row_end'], 0)
    array = int(target['menu_layout']['table_array'], 0)
    roots = []
    while mapped(word(array + 4 * len(roots))):
        roots.append(word(array + 4 * len(roots)))
    seen, pending = set(), list(roots)
    while pending:
        table = pending.pop()
        if table in seen:
            continue
        seen.add(table)
        assert word(table + 28) not in tables, hex(table)
        assert word(table + 4) & 0xffff not in properties, hex(table)
        rows = word(table + 20)
        if not rows:
            continue
        for index in range(1024):
            key, child = word(rows + 8 * index), word(rows + 8 * index + 4)
            if key == row_end:
                break
            assert key not in keys, (hex(table), hex(key))
            if child:
                assert mapped(child), hex(child)
                pending.append(child)
        else:
            raise AssertionError('unterminated stock rows: ' + hex(rows))
    assert len(roots) == 964 and len(seen) >= len(roots)
    # lib/menu-provider-stock/xp4 numbers the engine's pages above every stock table id.
    assert max(word(table + 28) for table in seen) == number('stock_table_id_max')

    # Table-header-shaped words anywhere in the image (also unrooted tables).
    descriptors = []
    for base, data in spans:
        for offset, (value,) in enumerate(struct.iter_unpack('<I', data[:len(data) // 4 * 4])):
            position = offset * 4
            if position >= 28 and value in tables:
                _, prop, page_size, zero, parent, rows, resources = struct.unpack_from('<7I', data, position - 28)
                if zero == 0 and 0 < page_size <= 128 and mapped(rows) and mapped(resources) and (parent == 0 or mapped(parent)):
                    descriptors.append(('table-id', hex(base + position - 28)))
            if value & 0xffff in properties and position + 28 <= len(data):
                prop, page_size, zero, parent, rows, resources, _ = struct.unpack_from('<7I', data, position)
                if zero == 0 and 0 < page_size <= 128 and mapped(rows) and mapped(resources) and (parent == 0 or mapped(parent)):
                    descriptors.append(('property', hex(base + position - 4)))
    assert not descriptors, descriptors

    for name in ('setup_func_set_rows', 'quick_menu_item_rows', 'quick_selectable_rows'):
        pointer = int(target['symbols'][name], 0)
        for index in range(128):
            key = word(pointer + 8 * index)
            if key == row_end:
                break
            assert key not in (keys if name == 'quick_selectable_rows' else values), (name, key)
        else:
            raise AssertionError('unterminated stock list: ' + name)


def test_xt30_menu_capacity_identity_reservations():
    """X-T30 2.01: the reserved lib/menu defaults against every stock menu table and raw word.

    xt30-201.h sets no XPP_MENU_* capacity macro, so the engine defaults in
    menu_entries.c are the reservation; capacity records them (entries ==
    declaration_bounds) instead of enlarging them as xt3-511's header does.
    """
    entry = registry.load('xt30-201')
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt30-201.json').read_text())
    capacity = target['menu_layout']['capacity']
    number = lambda key: int(capacity[key], 0) if isinstance(capacity[key], str) else capacity[key]
    assert number('entries') == target['menu_layout']['declaration_bounds']['entries'] == 30
    assert {key: capacity[key] for key in
            ('entry_property', 'entry_quick_id', 'entry_setup_id', 'fn_q_key_max',
             'entry_item', 'page_id', 'custom_save_id')} == dict(
        entry_property='0x7f01', entry_quick_id='0x7f02', entry_setup_id='0x7f03',
        fn_q_key_max='0x7e', entry_item='0x7f10', page_id='0x7f40', custom_save_id='0x7f80')
    header = (registry.ROOT / 'decomp/mods/targets/xt30-201.h').read_text()
    for macro in ('XPP_MENU_ENTRY_PROPERTY', 'XPP_MENU_ENTRY_QUICK_ID', 'XPP_MENU_ENTRY_SETUP_ID',
                  'XPP_MENU_ENTRY_KEY', 'XPP_MENU_ENTRY_ITEM', 'XPP_MENU_PAGE_ID',
                  'XPP_MENU_PAGES_MAX', 'XPP_MENU_VALUE_POOL', 'XPP_MENU_PAGE_ROWS',
                  'XPP_MENU_CAPACITY_CHECK'):
        assert f'#define {macro} ' not in header, macro
    manifest = registry.mapped_manifest(entry)
    spans = [(s['address'], (registry.ROOT / s['file']).read_bytes()) for s in manifest['sections']]
    assert all(hashlib.sha256(data).hexdigest() == s['sha256'] for s, (_, data) in zip(manifest['sections'], spans))

    def word(address):
        for base, data in spans:
            if base <= address and address + 4 <= base + len(data):
                return int.from_bytes(data[address - base:address - base + 4], 'little')
        raise AssertionError(hex(address))

    def mapped(pointer):
        return any(base <= pointer < base + len(data) for base, data in spans)

    entries, pages = number('entries'), number('pages')
    page_ids = set(range(number('page_id'), number('page_id') + pages))
    tables = (set(range(number('entry_quick_id'), number('entry_setup_id') + 2 * (entries - 1) + 1)) |
              page_ids |
              set(range(number('custom_save_id'), number('custom_save_id') + entries)))
    properties = set(range(number('entry_property'), number('entry_property') + 2 * entries, 2)) | page_ids
    keys = set(range(number('entry_item'), number('entry_item') + entries + pages))
    values = set(range(number('fn_q_key_max') - entries + 1, number('fn_q_key_max') + 1))
    # The default ranges overlap numerically across fields (table IDs, properties and
    # row keys are different namespaces, all in 0x7fxx); the census below is what
    # proves no stock table/property/row key uses its own field's reserved range.
    assert max(tables | keys | properties) < 0x8000
    assert number('fn_q_key_max') <= 0xff

    row_end = int(target['menu_layout']['row_end'], 0)
    array = int(target['menu_layout']['table_array'], 0)
    roots = []
    while mapped(word(array + 4 * len(roots))):
        roots.append(word(array + 4 * len(roots)))
    seen, pending = set(), list(roots)
    while pending:
        table = pending.pop()
        if table in seen:
            continue
        seen.add(table)
        assert word(table + 28) not in tables, hex(table)
        assert word(table + 4) & 0xffff not in properties, hex(table)
        rows = word(table + 20)
        if not rows:
            continue
        for index in range(1024):
            key, child = word(rows + 8 * index), word(rows + 8 * index + 4)
            if key == row_end:
                break
            assert key not in keys, (hex(table), hex(key))
            if child:
                assert mapped(child), hex(child)
                pending.append(child)
        else:
            raise AssertionError('unterminated stock rows: ' + hex(rows))
    assert len(roots) == 885 and len(seen) >= len(roots)

    descriptors = []
    for base, data in spans:
        for offset, (value,) in enumerate(struct.iter_unpack('<I', data[:len(data) // 4 * 4])):
            position = offset * 4
            if position >= 28 and value in tables:
                _, prop, page_size, zero, parent, rows, resources = struct.unpack_from('<7I', data, position - 28)
                if zero == 0 and 0 < page_size <= 128 and mapped(rows) and mapped(resources) and (parent == 0 or mapped(parent)):
                    descriptors.append(('table-id', hex(base + position - 28)))
            if value & 0xffff in properties and position + 28 <= len(data):
                prop, page_size, zero, parent, rows, resources, _ = struct.unpack_from('<7I', data, position)
                if zero == 0 and 0 < page_size <= 128 and mapped(rows) and mapped(resources) and (parent == 0 or mapped(parent)):
                    descriptors.append(('property', hex(base + position)))
    assert not descriptors, descriptors

    for name in ('setup_func_set_rows', 'quick_menu_item_rows', 'quick_selectable_rows'):
        pointer = int(target['symbols'][name], 0)
        for index in range(128):
            key = word(pointer + 8 * index)
            if key == row_end:
                break
            assert key not in (keys if name == 'quick_selectable_rows' else values), (name, key)
        else:
            raise AssertionError('unterminated stock list: ' + name)


def test_xt20_my_menu_add_items_capacity_covers_a_card():
    """ADD ITEMS offers every top-level mod row, so one group's list must hold the group's
    stock rows and every declared entry and page of a card.

    The bound is checked against the target header constants; the same comparison is a
    _Static_assert in lib/menu/xpp/my_menu.c. The 52-mod card's I.Q. group needs 18 + 46
    rows; a 63-row list made build_add_table_locked drop the whole group, so MY MENU
    could not offer a single mod row.
    """
    target = json.loads((registry.ROOT / 'decomp/mods/targets/xt20-211.json').read_text())
    header = (registry.ROOT / 'decomp/mods/targets/xt20-211.h').read_text()

    def macro(name):
        marker = f'#define {name} '
        for line in header.splitlines():
            if line.startswith(marker):
                return int(line[len(marker):].strip().rstrip('u'), 0)
        raise AssertionError(f'target header has no {name}')

    entries = target['menu_layout']['declaration_bounds']['entries']
    pages = macro('XPP_MENU_PAGES_MAX')
    assert entries == target['menu_layout']['capacity']['entries']
    assert pages == target['menu_layout']['capacity']['pages']
    required = macro('XPP_MY_MENU_ADD_IMAGE_STOCK_ROWS') + entries + pages
    assert macro('XPP_MY_MENU_ADD_MAX_ROWS') >= required, (
        'XPP_MY_MENU_ADD_MAX_ROWS must hold the I.Q. stock rows and every declared row')
    assert macro('XPP_FOCAL_MENU_MAX_ROWS') >= macro('XPP_MY_MENU_ADD_MAX_ROWS'), (
        'Focal scans at most XPP_FOCAL_MENU_MAX_ROWS rows of the ADD ITEMS list')


@pytest.mark.parametrize('firmware_id, tables_in_array', [('xs10-311', 1304), ('xt4-212', 1226)])
def test_xp4_menu_capacity_identity_reservations(firmware_id, tables_in_array):
    """X-S10 3.11 and X-T4 2.12: the reserved lib/menu identities (the target's defines, menu_layout.capacity) against every stock
    menu table, every table-header-shaped word of the mapped image and the stock Fn/Q lists.

    Both take the X-T3's identities with their own bounds: the template defaults (xt30-201) hold 31
    declarations at most, and their Fn/Q values 0x7e - e meet the X-S10's stock Fn keys (0x62..0x71)."""
    entry = registry.load(firmware_id)
    target = json.loads((registry.ROOT / f'decomp/mods/targets/{firmware_id}.json').read_text())
    capacity = target['menu_layout']['capacity']
    number = lambda key: int(capacity[key], 0) if isinstance(capacity[key], str) else capacity[key]
    assert number('entries') == target['menu_layout']['declaration_bounds']['entries']
    assert number('values') == target['menu_layout']['declaration_bounds']['values']
    defines = target['defines']
    for macro, key in (('XPP_MENU_PAGES_MAX', 'pages'), ('XPP_MENU_VALUE_POOL', 'value_pool'),
                       ('XPP_MENU_PAGE_ROWS', 'page_rows'), ('XPP_MENU_ENTRY_PROPERTY', 'entry_property'),
                       ('XPP_MENU_ENTRY_QUICK_ID', 'entry_quick_id'), ('XPP_MENU_ENTRY_SETUP_ID', 'entry_setup_id'),
                       ('XPP_MENU_ENTRY_KEY', 'fn_q_key_max'), ('XPP_MENU_ENTRY_ITEM', 'entry_item'),
                       ('XPP_MENU_PAGE_ID', 'page_id')):
        assert int(defines[macro], 0) == number(key), macro
    assert number('custom_save_id') == 0x7f80   # menu_entries.c CUSTOM_SAVE_ID
    manifest = registry.mapped_manifest(entry)
    spans = [(s['address'], (registry.ROOT / s['file']).read_bytes()) for s in manifest['sections']]
    assert all(hashlib.sha256(data).hexdigest() == s['sha256'] for s, (_, data) in zip(manifest['sections'], spans))

    def word(address):
        for base, data in spans:
            if base <= address and address + 4 <= base + len(data):
                return int.from_bytes(data[address - base:address - base + 4], 'little')
        raise AssertionError(hex(address))

    def mapped(pointer):
        return any(base <= pointer < base + len(data) for base, data in spans)

    entries, pages = number('entries'), number('pages')
    page_ids = set(range(number('page_id'), number('page_id') + pages))
    tables = (set(range(number('entry_quick_id'), number('entry_setup_id') + 2 * (entries - 1) + 1)) | page_ids |
              set(range(number('custom_save_id'), number('custom_save_id') + entries)))
    properties = set(range(number('entry_property'), number('entry_property') + 2 * entries, 2)) | page_ids
    keys = set(range(number('entry_item'), number('entry_item') + entries + pages))
    values = set(range(number('fn_q_key_max') - entries + 1, number('fn_q_key_max') + 1))
    # menu_entries.c's static assertions, restated for these bounds.
    assert number('entry_setup_id') + 2 * (entries - 1) < number('page_id')
    assert number('page_id') + pages <= number('custom_save_id') and number('custom_save_id') + entries <= 0x8000
    assert entries - 1 <= number('fn_q_key_max') <= 0xff
    assert not (tables - page_ids) & properties
    assert not (tables & keys or properties & keys) and max(tables | keys | properties) < 0x8000

    row_end = int(target['menu_layout']['row_end'], 0)
    array = int(target['menu_layout']['table_array'], 0)
    roots = []
    while mapped(word(array + 4 * len(roots))):
        roots.append(word(array + 4 * len(roots)))
    seen, pending = set(), list(roots)
    while pending:
        table = pending.pop()
        if table in seen:
            continue
        seen.add(table)
        assert word(table + 28) not in tables, hex(table)
        assert word(table + 4) & 0xffff not in properties, hex(table)
        rows = word(table + 20)
        if not rows:
            continue
        for index in range(1024):
            key, child = word(rows + 8 * index), word(rows + 8 * index + 4)
            if key == row_end:
                break
            assert key not in keys, (hex(table), hex(key))
            if child:
                assert mapped(child), hex(child)
                pending.append(child)
        else:
            raise AssertionError('unterminated stock rows: ' + hex(rows))
    assert len(roots) == tables_in_array and len(seen) >= len(roots)
    # lib/menu-provider-stock/xp4 numbers the engine's pages above every stock table id of the body it draws.
    assert 'stock_table_id_max' in capacity or firmware_id != 'xt4-212'
    if 'stock_table_id_max' in capacity:
        assert max(word(table + 28) for table in seen) == number('stock_table_id_max')

    descriptors = []
    for base, data in spans:
        for offset, (value,) in enumerate(struct.iter_unpack('<I', data[:len(data) // 4 * 4])):
            position = offset * 4
            if position >= 28 and value in tables:
                _, prop, page_size, zero, parent, rows, resources = struct.unpack_from('<7I', data, position - 28)
                if zero == 0 and 0 < page_size <= 128 and mapped(rows) and mapped(resources) and (parent == 0 or mapped(parent)):
                    descriptors.append(('table-id', hex(base + position - 28)))
            if value & 0xffff in properties and position + 28 <= len(data):
                prop, page_size, zero, parent, rows, resources, _ = struct.unpack_from('<7I', data, position)
                if zero == 0 and 0 < page_size <= 128 and mapped(rows) and mapped(resources) and (parent == 0 or mapped(parent)):
                    descriptors.append(('property', hex(base + position - 4)))
    assert not descriptors, descriptors

    # The Fn value list, the Q value list and the Q screen's item list: their table headers are facts symbols
    # (the X-S10 target names no row symbols); the rows pointer is header + 20.
    facts = json.loads(stock_facts.firmware_file(entry, 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
    for name in ('setup_func_set_table', 'quick_menu_item_table', 'quick_selectable_table'):
        rows = word(facts[name]['address'] + 20)
        for index in range(256):
            key = word(rows + 8 * index)
            if key == row_end:
                break
            assert key not in (keys if name == 'quick_selectable_table' else values), (name, hex(key))
        else:
            raise AssertionError('unterminated stock list: ' + name)

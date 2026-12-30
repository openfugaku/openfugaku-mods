#!/usr/bin/env python3
"""Generate xpp_menu_layout.h: the selected firmware's stock menu table layout.

Two inputs, both positively located:
  * the target's `menu_layout.ui_info`, where the Fn index and Q slot bytes sit;
  * the target's `menu_layout.table_header` (field names, offsets and types of the stock
    table header), which becomes `struct menu_table`;
  * the stock row lists of the six lists the SD card engine extends, read from the firmware
    image (their `<list>_rows` target symbols) up to the target's row-end key, so the row
    counts, keys and child pointers are the firmware's own.
Further facts come from the image itself: the stock tables of the Fn chooser, the Q popup
and the popups of the stock lists (found by their UI_MENU_TBLID name, whose position in the name
pool is the table's ID, checked against the header's ID word), the key each table answers to in
the key list, the property numbers of the Fn and Q value lists (their table headers), the Q
slot count (the row count of the Q list's parent) and the Fn buttons' properties (the cases of
`fn_index_property`, the firmware's map from Fn index to FUNCx property).
A target without the layout block, or whose rows, symbols or image bytes do not support
a list, refuses the build with the missing fact named."""
import struct
import json
from hashlib import sha256
from pathlib import Path

from decomp.mods.lib.resources.stock_choice_inputs import StockInputError, StockInputs, run_generator
from decomp.tools import mod_stock_package
from tools import firmware_registry as registry
from tools import stock_facts

# list macro name, rows symbol, table symbol
LISTS = (
    ('FUNC', 'setup_func_set_rows', 'setup_func_set_table'),
    ('QUICK', 'quick_menu_item_rows', 'quick_menu_item_table'),
    ('SELECTABLE', 'quick_selectable_rows', 'quick_selectable_table'),
    ('SETUP_SAVE', 'setup_save_rows', 'setup_save_table'),
    ('IMAGE', 'recmenu_image_rows', 'recmenu_image_table'),
    ('SETUP_ROOT', 'setup_rows', 'setup_table'),
)
# Stock tables found by name: macro role, stock_tables key. The engine's own tables copy their
# header (index, kind, flags, rows per page).
ROLES = (('CHOOSER', 'chooser'), ('QUICK', 'quick'), ('SETUP_OPTION', 'setup_option'), ('IMAGE_OPTION', 'image_option'))
NAME_PREFIX = b'UI_MENU_TBLID_'
HEADER_EXTRAS = ('kind', 'flags')   # optional header fields: written when the target's header has them
FIELD_TYPES = {'u8': ('unsigned char', 1), 'u16': ('unsigned short', 2), 'u32': ('unsigned int', 4),
               'rows': ('const struct menu_row *', 4), 'resources': ('const struct menu_resource *', 4)}
REQUIRED = ('index', 'property', 'rows_per_page', 'parent', 'rows', 'resources', 'id')
MAX_ROWS = 256
RESOURCE_BYTES = 0x30
# The icon word of a row's resource record in the Fn value list and the Q value list (the words
# lib/menu's engine writes for its rows).
ICON_WORDS = {'fn': 1, 'quick': 4}
MAX_KEYS = 1024
# The words that mark fn_index_property, a switch on its 1-based argument, then N + 1 case words. Every case and the
# default load one FUNCx property into r0. (word, mask of the bits that vary)
FN_SWITCH = ((0xe52db004, 0), (0xe28db000, 0), (0xe2400001, 0), (0xe3500000, 0xfff), (0x979ff100, 0),
             (0xea000000, 0xffffff))
MAX_FN_PROPERTIES = 32   # lib/menu keeps the Fn buttons an entry owns as the bits of one word


def number(value):
    return int(value, 0) if isinstance(value, str) else value


class SelectedMenuInputs:
    """Read the registered executable streams in one explicitly selected payload."""

    def __init__(self, entry, target):
        self.firmware_id = entry['id']
        self.inputs = {}
        selector = target.get('device_selector')
        if type(selector) is not int or selector <= 0:
            raise StockInputError(f'{self.firmware_id}: stock menu layout requires an explicit device selector')
        entry_hash = entry['source']['sha256']
        if target.get('firmware') != self.firmware_id or target.get('firmware_sha256') != entry_hash:
            raise StockInputError(f'{self.firmware_id}: selected stock menu target identifies different firmware')
        self.read_input(entry['_dir'] / 'firmware.json')
        self.read_input(registry.ROOT / 'tools/firmware_registry.py')
        self.read_input(registry.ROOT / 'decomp/mods/lib/resources/stock_choice_inputs.py')
        load_map = json.loads(self.read_input(stock_facts.firmware_file(entry, 'update-load-map.json')))
        if (load_map['format_version'], load_map['firmware_id'], load_map['firmware_sha256']) != (
                2, self.firmware_id, entry_hash):
            raise StockInputError(f'{self.firmware_id}: stock menu load map identifies different firmware')
        payloads = load_map['facts']['load_map']['value'].get('payloads', [])
        matches = [payload for payload in payloads if payload['device_selector'] == selector]
        if len(matches) != 1:
            raise StockInputError(f'{self.firmware_id}: device selector {selector} has no unique stock menu load map')
        units = matches[0]['facts']['load_map']['value']['units']
        registered = {number(stream['dat_offset']): stream for stream in entry['unpack']['streams']
                      if stream.get('executable')}
        streams = [(registered[unit['source']['dat_offset']], unit) for unit in units
                   if unit['source']['dat_offset'] in registered and unit['role'] == 'resident']
        if target.get('unit') not in {stream['name'] for stream, _ in streams}:
            raise StockInputError(f'{self.firmware_id}: stock menu target unit does not match device selector {selector}')
        self.spans = sorted(self.read_stream(entry, stream, unit) for stream, unit in streams)
        for (base, data), (following, _) in zip(self.spans, self.spans[1:]):
            if base + len(data) > following:
                raise StockInputError(f'{self.firmware_id}: selected stock menu streams overlap')

    def read_input(self, path):
        try:
            data = path.read_bytes()
        except OSError as error:
            raise StockInputError(f'{self.firmware_id}: stock menu file unavailable: {path.name}') from error
        self.inputs[str(path.relative_to(registry.ROOT))] = sha256(data).hexdigest()
        return data

    def json(self, path):
        return json.loads(self.read_input(path))

    def read_stream(self, entry, stream, unit):
        name, source = stream['name'], unit['source']
        address, size, digest = unit['address'], source['decoded_size'], source['sha256']
        if number(stream['base']) != address or stream['sha256'] != digest:
            raise StockInputError(f'{self.firmware_id}: {name} differs from the selected stock menu load map')
        try:
            directory = registry.unit_path(entry, 'mapped', name)
            manifest = registry.mapped_manifest(entry, name, verify_sizes=False)
        except registry.RegistryError as error:
            raise StockInputError(f'{self.firmware_id}: selected stock menu stream {name} is unavailable: {error}') from error
        if json.loads(self.read_input(directory / 'manifest.json')) != manifest:
            raise StockInputError(f'{self.firmware_id}: {name} manifest changed during stock menu generation')
        sections = manifest.get('sections', [])
        path = directory / f'{name}.bin'
        actual_file = str(path.relative_to(registry.ROOT))
        expected = (name, actual_file, address, source['dat_offset'], size, digest)
        fields = ('name', 'file', 'address', 'DAT_offset', 'size', 'sha256')
        if len(sections) != 1 or tuple(sections[0].get(key) for key in fields) != expected:
            raise StockInputError(f'{self.firmware_id}: {name} manifest differs from the selected stock menu load map')
        data = self.read_input(path)
        if len(data) != size or self.inputs[actual_file] != digest:
            raise StockInputError(f'{self.firmware_id}: {name} bytes differ from the selected stock menu load map')
        return address, data


def struct_lines(firmware_id, layout):
    header = layout.get('table_header')
    if not isinstance(header, dict) or not header.get('fields'):
        raise StockInputError(f'{firmware_id}: menu_layout.table_header is missing from the mod target')
    size, fields, lines, offset = number(header['size']), header['fields'], [], 0
    names = [field['name'] for field in fields]
    for name in REQUIRED:
        if name not in names:
            raise StockInputError(f'{firmware_id}: menu_layout.table_header has no {name!r} field')
    for field in fields:
        ctype, width = FIELD_TYPES[field['type']]
        at = number(field['offset'])
        if at != offset or at % width:
            raise StockInputError(f'{firmware_id}: menu_layout.table_header field {field["name"]!r} at '
                                  f'{at:#x} does not follow the previous field ({offset:#x}) at its natural alignment')
        lines.append(f'    {ctype} {field["name"]};')
        offset += width
    if offset != size:
        raise StockInputError(f'{firmware_id}: menu_layout.table_header fields end at {offset:#x}, size is {size:#x}')
    named = REQUIRED + tuple(extra for extra in HEADER_EXTRAS if extra in names)
    values = [f'{field["name"]}_' if field['name'] in named else '0' for field in fields]
    out = ['struct menu_table {', *lines, '};',
           '/* Every field in the target\'s order; the fields stock leaves unnamed or zero are written as 0.',
           ' * kind_ and flags_ are written only when the target\'s header has those fields. */',
           '#define XPP_MENU_TABLE(' + ', '.join(f'{name}_' for name in (*REQUIRED, *HEADER_EXTRAS)) + ') \\\n    ((struct menu_table){ '
           + ', '.join(values) + ' })',
           '#define XPP_MENU_ROWS_OFFSET __builtin_offsetof(struct menu_table, rows)',
           '#define XPP_MENU_RESOURCES_OFFSET __builtin_offsetof(struct menu_table, resources)',
           '/* The stock table stores 32-bit addresses. Host probes are 64-bit and never\n'
           ' * place this struct, so the layout assertions belong to the camera build. */',
           '#if __SIZEOF_POINTER__ == 4',
           f'_Static_assert(sizeof(struct menu_table) == {size:#x}, "stock menu table header size");']
    out += [f'_Static_assert(__builtin_offsetof(struct menu_table, {field["name"]}) == {number(field["offset"]):#x}, '
            f'"stock menu table header layout");' for field in fields]
    out += ['#endif']
    return out


def read_word(spans, address, firmware_id):
    for start, data in spans:
        if start <= address <= start + len(data) - 4:
            return struct.unpack_from('<I', data, address - start)[0]
    raise StockInputError(f'{firmware_id}: stock menu rows at {address:#x} are outside the firmware image')


def read_bytes(spans, address, size, firmware_id):
    for start, data in spans:
        if start <= address and address + size <= start + len(data):
            return data[address - start:address - start + size]
    raise StockInputError(f'{firmware_id}: stock menu data at {address:#x} is outside the firmware image')


def read_header(spans, layout, address, firmware_id):
    """The stock table header at address as {field name: value}, by the target's table_header."""
    values = {}
    for field in layout['table_header']['fields']:
        width = FIELD_TYPES[field['type']][1]
        raw = read_bytes(spans, address + number(field['offset']), width, firmware_id)
        values[field['name']] = int.from_bytes(raw, 'little')
    return values


def name_ordinal(spans, name, firmware_id):
    """Position of UI_MENU_TBLID_<name> in the pool of consecutive table ID names (the table's ID)."""
    needle = b'\0' + NAME_PREFIX + name.encode() + b'\0'
    found = [(start, data, data.find(needle)) for start, data in spans if needle in data]
    if len(found) != 1:
        raise StockInputError(f'{firmware_id}: the name pool has no single {NAME_PREFIX.decode()}{name} string')
    _, data, at = found[0]
    at += 1
    ordinal = 0
    while True:                         # strings are packed; padding between them is only NULs
        end = at
        while data[end - 1:end] == b'\0':
            end -= 1
        begin = data.rfind(b'\0', 0, end) + 1
        if data[begin:begin + len(NAME_PREFIX)] != NAME_PREFIX or begin >= at:
            return ordinal
        ordinal, at = ordinal + 1, begin


def stock_table(firmware, layout, name, firmware_id):
    """Address and header of the stock table with the UI_MENU_TBLID name, from the pointer array."""
    # A target whose name pool and table IDs diverge (X-E4 2.01: 1183 tables, 1170 names) names
    # the table's ID in menu_layout.stock_table_ids; the header's ID word still has to agree.
    declared = (layout.get('stock_table_ids') or {}).get(name)
    ordinal = number(declared) if declared is not None else name_ordinal(firmware.spans, name, firmware_id)
    address = read_word(firmware.spans, number(layout['table_array']) + 4 * ordinal, firmware_id)
    header = read_header(firmware.spans, layout, address, firmware_id)
    if header['id'] != ordinal:
        raise StockInputError(f'{firmware_id}: UI_MENU_TBLID_{name} is name {ordinal} but the table at {address:#x} '
                              f'has ID {header["id"]}')
    return address, header


def key_of(firmware, layout, address, firmware_id):
    """The key menu_table_by_key answers with the table at address, from the key list."""
    place = layout.get('key_list')
    if not isinstance(place, dict):
        raise StockInputError(f'{firmware_id}: menu_layout.key_list (menu_table_by_key\'s key list) is missing')
    at, width, stride = number(place['address']), place['key_bytes'], number(place['stride'])
    for _ in range(MAX_KEYS):
        table = read_word(firmware.spans, at + 4, firmware_id)
        if table == 0:
            break
        if table == address:
            return int.from_bytes(read_bytes(firmware.spans, at, width, firmware_id), 'little')
        at += stride
    raise StockInputError(f'{firmware_id}: the key list has no key for the table at {address:#x}')


def row_count(firmware, layout, address, row_end, firmware_id):
    rows = read_word(firmware.spans, address + field_offset(layout, 'rows'), firmware_id)
    for count in range(MAX_ROWS):
        if read_word(firmware.spans, rows + 8 * count, firmware_id) == row_end:
            return count
    raise StockInputError(f'{firmware_id}: rows at {rows:#x} have no {row_end:#x} end key within {MAX_ROWS} rows')


def field_offset(layout, name):
    return next(number(field['offset']) for field in layout['table_header']['fields'] if field['name'] == name)


def rotated_immediate(word):
    value, rotate = word & 0xff, 2 * (word >> 8 & 0xf)
    return (value >> rotate | value << (32 - rotate)) & 0xffffffff


def r0_constant(word):
    """The constant an unconditional `movw r0, #imm16` or `mov r0, #imm` loads, or None."""
    if word & 0xfff0f000 == 0xe3000000:
        return (word >> 4) & 0xf000 | word & 0xfff
    if word & 0xfffff000 == 0xe3a00000:
        return rotated_immediate(word)
    return None


def fn_properties(firmware, symbols, value_list_property, firmware_id):
    """(first, count): the FUNCx properties of the Fn buttons, the values of fn_index_property.

    setp_apply_row stores a choice in the Fn value list to fn_index_property(Fn index), and
    fn_button_press reads the pressed button through it, so its cases are the buttons' properties.
    They must form one run starting at the value list's own property (the switch default), which
    lib/menu numbers its Fn slots from. A switch of another shape, or cases with a hole or a
    repeat, are refused."""
    if 'fn_index_property' not in symbols:
        raise StockInputError(f'{firmware_id}: target symbol fn_index_property unavailable')
    entry = symbols['fn_index_property']
    words = [read_word(firmware.spans, entry + 4 * i, firmware_id) for i in range(len(FN_SWITCH))]
    if any(word & ~mask != want for word, (want, mask) in zip(words, FN_SWITCH)):
        raise StockInputError(f'{firmware_id}: fn_index_property ({entry:#x}) is not the 1-based Fn index switch')
    branch = words[5] & 0xffffff
    default = entry + 20 + 8 + 4 * (branch - 0x1000000 if branch & 0x800000 else branch)
    cases = rotated_immediate(words[3]) + 1
    # A case that branches to the default is an unused Fn index (X-S10 3.11 indexes 21 to 23), no property of its own.
    targets = [default] + [target for target in (read_word(firmware.spans, entry + 24 + 4 * i, firmware_id)
                                                 for i in range(cases)) if target != default]
    properties = []
    for target in targets:
        value = r0_constant(read_word(firmware.spans, target, firmware_id))
        if value is None:
            raise StockInputError(f'{firmware_id}: fn_index_property ({entry:#x}) case at {target:#x} loads no property')
        properties.append(value)
    first, last = min(properties), max(properties)
    holes = sorted(set(range(first, last + 1)) - set(properties))
    if len(set(properties)) != len(properties) or holes:
        raise StockInputError(f'{firmware_id}: fn_index_property ({entry:#x}) properties {first:#x}..{last:#x} '
                              f'are not one run of distinct properties (missing: {[hex(p) for p in holes]})')
    if first != value_list_property or properties[0] != first:
        raise StockInputError(f'{firmware_id}: fn_index_property ({entry:#x}) starts at {first:#x} with the default '
                              f'{properties[0]:#x}, not at the Fn value list property {value_list_property:#x}')
    if last - first + 1 > MAX_FN_PROPERTIES:
        raise StockInputError(f'{firmware_id}: {last - first + 1} Fn properties, more than {MAX_FN_PROPERTIES}')
    return first, last - first + 1


def section_lists(firmware, layout, row_end, firmware_id):
    """Bind optional native sections through their checked firmware tables."""
    sections = layout.get('section_lists', {})
    if not sections:
        return []
    lines, bindings = [], []
    for role, spec in sections.items():
        address, header = stock_table(firmware, layout, spec['table'], firmware_id)
        label_word = spec['label_word']
        count = row_count(firmware, layout, address, row_end, firmware_id)
        if not count or label_word not in (0, 1, 2):
            raise StockInputError(f'{firmware_id}: invalid stock section {role}')
        lines.append(f'#define XPP_STOCK_SECTION_{role.upper()}_PAGE_ROWS {header["rows_per_page"]}u')
        lines.append(f'#define XPP_STOCK_SECTION_{role.upper()}_PROPERTY {header["property"]:#x}u')
        base = header['rows']
        stock = [f'{{{read_word(firmware.spans, base + 8 * i, firmware_id):#x}u, '
                 f'{read_word(firmware.spans, base + 8 * i + 4, firmware_id):#x}u}}'
                 for i in range(count)]
        lines.append(f'#define XPP_STOCK_SECTION_{role.upper()} ' + ', '.join(stock))
        bindings.append(f'M({role}, XPP_MENU_SETUP_{role.upper()}, {address:#x}u, {base:#x}u, '
                        f'{header["resources"]:#x}u, {count}, {label_word}, {header["index"]:#x}u, '
                        f'XPP_STOCK_SECTION_{role.upper()})')
    return [*lines, '#define XPP_STOCK_SECTION_LISTS(M) \\\n    ' + ' \\\n    '.join(bindings)]


def section_row_keys(firmware, layout, row_end, firmware_id):
    """#defines of the section rows a target names (`section_lists.<role>.rows`): the key a mod's row is placed after."""
    lines = []
    for role, spec in layout.get('section_lists', {}).items():
        named = spec.get('rows')
        if not named:
            continue
        address, header = stock_table(firmware, layout, spec['table'], firmware_id)
        keys = {read_word(firmware.spans, header['rows'] + 8 * i, firmware_id)
                for i in range(row_count(firmware, layout, address, row_end, firmware_id))}
        for name, key in named.items():
            if number(key) not in keys:
                raise StockInputError(f'{firmware_id}: stock section {role} has no row {key} ({name})')
            lines.append(f'#define XPP_STOCK_SECTION_{role.upper()}_KEY_{name.upper()} {number(key):#x}u')
    return lines


def my_menu_table_ids(firmware, layout, symbols, row_end, firmware_id):
    root = symbols.get('my_menu_setting_table')
    if root is None:
        return []
    if row_count(firmware, layout, root, row_end, firmware_id) != 3:
        raise StockInputError(f'{firmware_id}: MY MENU SETTING must link ADD ITEMS, RANK and REMOVE')
    stock = read_header(firmware.spans, layout, root, firmware_id)
    children = []
    for row in range(3):
        address = read_word(firmware.spans, stock['rows'] + 8 * row + 4, firmware_id)
        child = read_header(firmware.spans, layout, address, firmware_id)
        if child['parent'] != root:
            raise StockInputError(f'{firmware_id}: MY MENU SETTING row {row} has an unexpected child parent')
        children.append((address, child))
    add_address, add = children[0]
    group_count = row_count(firmware, layout, add_address, row_end, firmware_id)
    if not group_count:
        raise StockInputError(f'{firmware_id}: MY MENU ADD ITEMS has no valid group rail')
    groups = []
    for row in range(group_count):
        address = read_word(firmware.spans, add['rows'] + 8 * row + 4, firmware_id)
        group = read_header(firmware.spans, layout, address, firmware_id)
        if group['parent'] != add_address:
            raise StockInputError(f'{firmware_id}: MY MENU ADD ITEMS row {row} has an unexpected child parent')
        groups.append(f'X({group["id"]}u)')
    return [
        f'#define XPP_FOCAL_MY_MENU_SETTINGS_TABLE {stock["id"]}u',
        *(f'#define XPP_FOCAL_MY_MENU_{role}_TABLE {child["id"]}u'
          for role, (_, child) in zip(('ADD', 'SORT', 'REMOVE'), children, strict=True)),
        '#define XPP_FOCAL_MY_MENU_ADD_GROUPS(X) ' + ' '.join(groups),
    ]


def table_facts(firmware, layout, symbols, by_address, row_end, firmware_id):
    """The #defines for the engine's tables and property numbers, from stock headers."""
    tables = layout.get('stock_tables')
    if not isinstance(tables, dict) or not isinstance(layout.get('table_array'), str):
        raise StockInputError(f'{firmware_id}: menu_layout.table_array and menu_layout.stock_tables '
                              f'(chooser, quick, setup_option, image_option) are missing from the mod target')
    names = [field['name'] for field in layout['table_header']['fields']]
    defines = [f'struct xpp_menu_head {{ unsigned int index;' + (' unsigned char kind, flags;' if all(e in names for e in HEADER_EXTRAS) else '') + ' };']
    for extra in HEADER_EXTRAS:
        defines.append(f'#define XPP_HEAD_{extra.upper()}(head_) ' + (f'((head_).{extra})' if extra in names else '0u'))
    externs = {}

    def role(macro, header):
        for field in ('index', 'rows_per_page', *HEADER_EXTRAS):
            defines.append(f'#define XPP_{macro}_{field.upper()} {header.get(field, 0):#x}u')
        extras = ''.join(f', {header[extra]:#x}u' for extra in HEADER_EXTRAS if extra in names)
        defines.append(f'#define XPP_{macro}_HEAD {{ {header["index"]:#x}u{extras} }}')

    headers = {}
    for macro, key in ROLES:
        if key not in tables:
            raise StockInputError(f'{firmware_id}: menu_layout.stock_tables has no {key!r} table name')
        address, headers[macro] = stock_table(firmware, layout, tables[key], firmware_id)
        role(macro, headers[macro])
        headers[macro]['address'] = address
    list_headers = {}
    for macro, _, table_symbol in LISTS:
        if table_symbol not in symbols:
            raise StockInputError(f'{firmware_id}: stock table of the {macro.lower()} list unavailable: '
                                  f'target symbol {table_symbol}')
        list_headers[macro] = read_header(firmware.spans, layout, symbols[table_symbol], firmware_id)
        list_headers[macro]['address'] = symbols[table_symbol]
    for name, symbol in sorted((layout.get('list_heads') or {}).items()):
        if symbol not in symbols:
            raise StockInputError(f'{firmware_id}: menu_layout.list_heads.{name}: target symbol {symbol} unavailable')
        head = read_header(firmware.spans, layout, symbols[symbol], firmware_id)
        extras = ''.join(f', {head[extra]:#x}u' for extra in HEADER_EXTRAS if extra in names)
        defines.append(f'#define XPP_{name.upper()}_LIST_HEAD {{ {head["index"]:#x}u{extras} }}')
    chooser, quick = headers['CHOOSER'], headers['QUICK']
    if chooser['parent'] != 0 or quick['parent'] != symbols['quick_selectable_table']:
        raise StockInputError(f'{firmware_id}: the stock Fn chooser must have no parent and the Q popup '
                              f'quick_selectable_table as parent')
    defines.append(f'#define XPP_CHOOSER_ID {chooser["id"]:#x}u')
    defines.append(f'#define XPP_PIXEL_CHOOSER_KEY {key_of(firmware, layout, chooser["address"], firmware_id):#x}u')
    page = list_headers['SETUP_SAVE']
    pages = {headers['SETUP_OPTION']['rows_per_page'], headers['IMAGE_OPTION']['rows_per_page'], page['rows_per_page']}
    if len(pages) != 1:
        raise StockInputError(f'{firmware_id}: the list popups and pages disagree on rows per page: {sorted(pages)}')
    defines.append(f'#define XPP_LIST_ROWS_PER_PAGE {pages.pop():#x}u')
    role('PAGE', page)
    defines.append(f'#define XPP_PAGE_KEY {key_of(firmware, layout, page["address"], firmware_id):#x}u')
    properties = {list_headers[m]['property'] for m in ('SETUP_SAVE', 'IMAGE', 'SETUP_ROOT', 'SELECTABLE')}
    if len(properties) != 1:
        raise StockInputError(f'{firmware_id}: the stock lists of menu items disagree on their property: '
                              f'{sorted(hex(p) for p in properties)}')
    defines.append(f'#define XPP_MENUCOM_PROPERTY {properties.pop():#x}u')
    rows = layout.get('image_size_rows')
    if not isinstance(rows, dict) or any(not isinstance(rows.get(k), int) for k in ('fn', 'quick')):
        raise StockInputError(f'{firmware_id}: menu_layout.image_size_rows (the IMAGE SIZE row of the Fn and Q '
                              f'value lists, whose icons mod rows draw) is missing from the mod target')
    for macro, (name, resources_symbol, word) in (('FN', ('fn', 'setup_func_set_resources', ICON_WORDS['fn'])),
                                                   ('QUICK', ('quick', 'quick_menu_item_resources', ICON_WORDS['quick']))):
        if resources_symbol not in symbols:
            raise StockInputError(f'{firmware_id}: target symbol {resources_symbol} unavailable')
        icon = read_word(firmware.spans, symbols[resources_symbol] + RESOURCE_BYTES * rows[name] + 4 * word, firmware_id)
        if icon >> 24 != 0xff:
            raise StockInputError(f'{firmware_id}: {resources_symbol} row {rows[name]} word {word} is {icon:#x}, '
                                  f'not an icon ID')
        defines.append(f'#define XPP_{macro}_ENTRY_ICON {icon:#x}u')
    first, count = fn_properties(firmware, symbols, list_headers['FUNC']['property'], firmware_id)
    defines.append('/* The Fn buttons\' FUNCx properties: every value of fn_index_property. */')
    defines.append(f'#define XPP_FN_PROPERTY {first:#x}u')
    defines.append(f'#define XPP_FN_PROPERTIES {count}u')
    quick = list_headers['QUICK']
    defines.append(f'#define XPP_Q_PROPERTY {quick["property"]:#x}u')
    grid = read_header(firmware.spans, layout, quick['parent'], firmware_id)
    slots = row_count(firmware, layout, quick['parent'], row_end, firmware_id)
    defines.append(f'#define XPP_Q_PROPERTIES {slots}u')
    # All slot rows open one assignment table on firmware that uses this route.
    if slots and all(read_word(firmware.spans, grid['rows'] + 8 * row + 4, firmware_id) ==
                     quick['address'] for row in range(slots)):
        defines.append(f'#define XPP_Q_GRID_TABLE {grid["id"]}u')
        defines.append(f'#define XPP_Q_GRID_PROPERTY {grid["property"]:#x}u')
        defines.append(f'#define XPP_Q_ASSIGNMENT_TABLE {quick["id"]}u')
    defines.extend(my_menu_table_ids(firmware, layout, symbols, row_end, firmware_id))
    return defines


def resident_icon_defines(resources, firmware_id):
    """Bind the split descriptor tables without depending on an active code overlay."""
    expected = dict(width_offset=0, height_offset=2, kind_offset=4, data_offset=8,
                    width_bytes=2, height_bytes=2, kind_bytes=1, data_bytes=4)
    if resources.get('stride') != 12 or resources.get('layout') != expected:
        raise StockInputError(f'{firmware_id}: unsupported resident icon descriptor layout')
    split, last = (resources[key] for key in ('final_first_index', 'last_index'))
    if not 0 < split <= last < 0x1000000:
        raise StockInputError(f'{firmware_id}: invalid resident icon descriptor bounds')
    table, final = (resources[key] for key in ('table', 'final_table'))
    sections = resources['initialized_sections']
    for address, count in ((table, split), (final, last - split + 1)):
        if address <= 0 or address & 3 or not any(
                section['address'] <= address
                and address + 12 * count <= section['address'] + section['size']
                for section in sections if section['source']['compression'] == 'raw'):
            raise StockInputError(f'{firmware_id}: icon descriptors at {address:#x} lack resident initialized storage')
    return [
        f'#define XPP_STOCK_ICON_TABLE {table:#x}u',
        f'#define XPP_STOCK_ICON_FINAL_TABLE {final:#x}u',
        f'#define XPP_STOCK_ICON_SPLIT_INDEX {split:#x}u',
        f'#define XPP_STOCK_ICON_LAST_INDEX {last:#x}u',
    ]


def generate(out, firmware_id, *, target=None):
    entry = registry.load(firmware_id)
    selected = bool(entry['unpack'].get('independent_streams'))
    if selected:
        firmware = SelectedMenuInputs(entry, target or {})
        target_path = (Path('decomp/mods/targets') / target['name'] / f"device-{target['device_selector']}"
                       / f"{target['name']}.json")
        firmware.inputs[target_path.as_posix()] = sha256((registry.ROOT / target_path).read_bytes()).hexdigest()
    else:
        if target is not None and target.get('device_selector') is not None:
            raise StockInputError(f'{firmware_id}: stock menu layout has no selected payload')
        firmware = StockInputs(firmware_id)
        target = firmware.json(Path('decomp/mods/targets') / f'{firmware.target_name}.json')
    layout = target.get('menu_layout')
    if not isinstance(layout, dict):
        raise StockInputError(f'{firmware_id}: the mod target has no menu_layout block (table header layout, row-end key)')
    row_end = number(layout.get('row_end', -1))
    if row_end < 0:
        raise StockInputError(f'{firmware_id}: menu_layout.row_end is missing from the mod target')
    words = layout.get('text_words')
    if not isinstance(words, dict) or any(k not in words for k in ('label_tag', 'label_tag_mask', 'declared_bias')):
        raise StockInputError(f'{firmware_id}: menu_layout.text_words (label_tag, label_tag_mask, declared_bias) '
                              f'is missing from the mod target')
    tag, mask, bias = (number(words[k]) for k in ('label_tag', 'label_tag_mask', 'declared_bias'))
    names = None if selected else firmware.optional_fact('menu_setting_names')
    osd_frame = None
    if names is not None:
        osd_frame = names.get('UI_SETP_OSD_FRAME')
        if type(osd_frame) is not int or sum(value == osd_frame for value in names.values()) != 1:
            raise StockInputError(f'{firmware_id}: UI_SETP_OSD_FRAME is not one located setting')
    objects = layout.get('object_types')
    if not isinstance(objects, dict) or any(not isinstance(objects.get(k), str) for k in ('message', 'text', 'icon')):
        raise StockInputError(f'{firmware_id}: menu_layout.object_types (message, text, icon) is missing from the mod target')
    message, text, icon = (number(objects[k]) for k in ('message', 'text', 'icon'))
    bounds = layout.get('declaration_bounds')
    if (not isinstance(bounds, dict) or any(not isinstance(bounds.get(k), int) or bounds[k] < 1
                                            for k in ('entries', 'values'))):
        raise StockInputError(f'{firmware_id}: menu_layout.declaration_bounds (entries, values) '
                              f'is missing from the mod target')
    if tag & ~mask or tag & 0xfff:
        raise StockInputError(f'{firmware_id}: menu_layout.text_words.label_tag {tag:#x} must lie inside its mask '
                              f'{mask:#x} and leave the low 12 bits for the label index')
    mapped_symbols = {} if selected else firmware.mapped_symbols
    declared = mod_stock_package.address_declarations(registry.ROOT, target, read_json=firmware.json)
    symbols = {**mapped_symbols, **{name: number(value) for name, value in declared.items()}}
    by_address = {}
    for name, address in sorted(symbols.items()):
        by_address.setdefault(address, name)
    header = ['/* Generated from the mod target menu_layout: the stock table header. */',
              '#ifndef XPP_MENU_HEADER_H', '#define XPP_MENU_HEADER_H',
              f'#define XPP_MENU_ROW_END {row_end:#x}u',
              '/* Resource words of mod text: a label is XPP_TEXT_TAG | index; a declaration (XPP_MENU_TEXT)',
              ' * is named by its address plus XPP_DECLARED_TEXT_BIAS. */',
              f'#define XPP_TEXT_TAG {tag:#x}u', f'#define XPP_TEXT_TAG_MASK {mask:#x}u',
              f'#define XPP_DECLARED_TEXT_BIAS {bias:#x}u',
              '/* OSD object type bytes (+0xc): a message names its text by resource word, a text object',
              ' * by pointer; an icon object draws an icon ID. */',
              f'#define XPP_OBJECT_MESSAGE {message:#x}u', f'#define XPP_OBJECT_TEXT {text:#x}u',
              f'#define XPP_OBJECT_ICON {icon:#x}u',
              '/* Declarations per card and values per entry the engine\'s static tables hold. */',
              f'#define XPP_MENU_BOUND_ENTRIES {bounds["entries"]}',
              f'#define XPP_MENU_BOUND_VALUES {bounds["values"]}']
    if osd_frame is not None:
        header += [
            '/* UI_SETP_OSD_FRAME, the framing guideline setting the stock guide drawers read. */',
            f'#define XPP_OSD_FRAME_SETTING {osd_frame:#x}u',
        ]
    rows = section_row_keys(firmware, layout, row_end, firmware_id)
    if rows:
        header += ['/* Rows of stock lists the target names, as the anchor of a mod\'s row. */', *rows]
    header += ['', *struct_lines(firmware_id, layout), '', '#endif', '']
    (out / 'xpp_menu_header.h').write_text('\n'.join(header))
    lines = ['/* Generated from the mod target menu_layout and the stock row lists of the firmware image. */',
             '#ifndef XPP_MENU_LAYOUT_H', '#define XPP_MENU_LAYOUT_H', '#include "xpp_menu_header.h"', '']
    if layout.get('resident_icon_descriptors'):
        if selected:
            raise StockInputError(f'{firmware_id}: resident icon descriptors require unambiguous resource facts')
        lines += resident_icon_defines(firmware.fact('menu_resources'), firmware_id)
    ui_info = layout.get('ui_info')
    if not isinstance(ui_info, dict):
        raise StockInputError(f'{firmware_id}: menu_layout.ui_info (Fn index and Q slot bytes) is missing from the mod target')
    for field, macro in (('fn_index', 'FN_INDEX'), ('quick_slot', 'QUICK_SLOT')):
        place = ui_info.get(field)
        if not isinstance(place, dict) or place.get('symbol') not in symbols:
            raise StockInputError(f'{firmware_id}: menu_layout.ui_info.{field} must name a target symbol')
        lines += ['', f'extern char {place["symbol"]}[];',
                  f'#define XPP_UI_INFO_{macro} ((volatile unsigned char *)({place["symbol"]} + {number(place.get("offset", 0)):#x}))']
    # The word stock's getter of the Q function list's property adds to the first slot property (its applier
    # uses the quick_slot byte). A body that has not located it gets a null pointer, which its readers test.
    place = ui_info.get('quick_tile')
    if place is None:
        lines += ['', '#define XPP_UI_INFO_QUICK_TILE ((volatile unsigned int *)0)']
    elif not isinstance(place, dict) or place.get('symbol') not in symbols:
        raise StockInputError(f'{firmware_id}: menu_layout.ui_info.quick_tile must name a target symbol')
    else:
        declared = '' if place['symbol'] in {ui_info[field]['symbol'] for field in ('fn_index', 'quick_slot')} \
            else f'extern char {place["symbol"]}[];'
        lines += ['', *([declared] if declared else []),
                  f'#define XPP_UI_INFO_QUICK_TILE ((volatile unsigned int *)({place["symbol"]} + {number(place.get("offset", 0)):#x}))']
    externs, defines = {}, []
    for macro, rows_symbol, _ in LISTS:
        if rows_symbol not in symbols:
            raise StockInputError(f'{firmware_id}: stock rows of {macro.lower()} list unavailable: '
                                  f'target symbol {rows_symbol}')
        base, rows = symbols[rows_symbol], []
        for index in range(MAX_ROWS):
            key = read_word(firmware.spans, base + 8 * index, firmware_id)
            if key == row_end:
                break
            child = read_word(firmware.spans, base + 8 * index + 4, firmware_id)
            rows.append((key, child))
        else:
            raise StockInputError(f'{firmware_id}: stock rows {rows_symbol} ({base:#x}) have no {row_end:#x} end key '
                                  f'within {MAX_ROWS} rows')
        initializers = []
        for key, child in rows:
            if child and child in by_address:
                externs[by_address[child]] = None
                initializers.append(f'{{{key:#x}, (unsigned int){by_address[child]}}}')
            else:
                initializers.append(f'{{{key:#x}, {child:#x}}}')
        defines.append(f'#define XPP_STOCK_{macro}_ROWS {len(rows)}')
        defines.append(f'#define XPP_STOCK_{macro}_ROW_LIST \\\n    ' + ', \\\n    '.join(initializers))
    if 'recmenu_movie_rows' in symbols:
        base, rows = symbols['recmenu_movie_rows'], []
        for index in range(MAX_ROWS):
            key = read_word(firmware.spans, base + 8 * index, firmware_id)
            if key == row_end:
                break
            child = read_word(firmware.spans, base + 8 * index + 4, firmware_id)
            rows.append((key, child))
        else:
            raise StockInputError(f'{firmware_id}: stock rows recmenu_movie_rows ({base:#x}) have no {row_end:#x} '
                                  f'end key within {MAX_ROWS} rows')
        initializers = []
        for key, child in rows:
            if child and child in by_address:
                externs[by_address[child]] = None
                initializers.append(f'{{{key:#x}, (unsigned int){by_address[child]}}}')
            else:
                initializers.append(f'{{{key:#x}, {child:#x}}}')
        defines.append(f'#define XPP_STOCK_MOVIE_ROWS {len(rows)}')
        defines.append('#define XPP_STOCK_MOVIE_ROW_LIST \\\n    ' + ', \\\n    '.join(initializers))
    lines += ['', *(f'extern char {name}[];' for name in sorted(externs)), '', *defines, '',
              *table_facts(firmware, layout, symbols, by_address, row_end, firmware_id), '',
              *section_lists(firmware, layout, row_end, firmware_id), '', '#endif', '']
    (out / 'xpp_menu_layout.h').write_text('\n'.join(lines))
    firmware.inputs['decomp/mods/lib/menu/xpp-layout/generate.py'] = sha256(Path(__file__).read_bytes()).hexdigest()
    return firmware.inputs


if __name__ == '__main__':
    def generate_target(out, target):
        out.mkdir(parents=True, exist_ok=True)
        return generate(out, target['firmware'], target=target)

    run_generator(generate_target, target_context=True)

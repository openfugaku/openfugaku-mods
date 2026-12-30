"""The catalog menu manifest of an X-Processor Pro image (tools/walkthroughs/XPP.md).

Read once from the linked ELF, after the image's regions are verified and written: the
X70_MENU_ITEM declarations lib/menu/xpp serves (`.x70mod.menu_settings` records name each
one), in the record layout its walkthrough contract publishes, the ELF's defined symbols, and
the installed regions as the build's memory. Pure host inspection: no guest execution.
"""
import hashlib
import json
import struct
from collections import Counter

from decomp.tools.mod_elf import load_elf
from decomp.tools import mod_menu_control_rows, mod_menu_tree
from decomp.tools.mod_menu_manifest import SCHEMA_URI, validate

CONTRACT_SECTION = '.xpp.menu_walkthrough_layout'
CONTRACT_MAGIC = 0x4d575058
CONTRACT_FIELDS = ('magic', 'version', 'item_size', 'parent', 'parent_item', 'label', 'key', 'page',
                   'open_page', 'activate', 'fn_action', 'choices', 'choice_labels', 'dynamic_choices',
                   'choice_capacity', 'choice_size', 'choice_value', 'list_value',
                   # Version 2: prepare()'s row order, as guest addresses and key bases.
                   'items', 'first_item', 'entries', 'pages', 'page_count', 'entry_item', 'page_item')
# The link script's bounds of the `.x70mod.menu_settings` records (mod_sd_card_a7's .rodata).
SETTINGS_BOUNDS = ('__x70_menu_settings_start', '__x70_menu_settings_end')
SETTING_SIZE = 12          # struct xpp_menu_setting: item, name, feature
MAX_CHOICES = 256
FILE = 'menu-manifest.json'


class Image:
    def __init__(self, elf_bytes):
        self.elf = load_elf(elf_bytes)
        if self.elf.elfclass != 32 or not self.elf.little_endian:
            raise ValueError('X-Processor Pro mods must be little-endian ELF32')

    def word(self, address):
        return struct.unpack('<I', self.elf.read(address, 4))[0]

    def string(self, address):
        text = bytearray()
        while len(text) < 256:
            byte = self.elf.read(address + len(text), 1)
            if byte == b'\0':
                return text.decode('ascii')
            text += byte
        raise ValueError(f'Unterminated menu string at {address:#x}')

    def contract(self):
        section = self.elf.get_section_by_name(CONTRACT_SECTION)
        if section is None:
            return None
        if section['sh_flags'] & 2:
            raise ValueError('Invalid X-Processor Pro menu walkthrough contract')
        return contract(section.data())


def contract(data):
    """The walkthrough contract's fields from the bytes of its unloaded section."""
    if len(data) != 4 * len(CONTRACT_FIELDS):
        raise ValueError('Invalid X-Processor Pro menu walkthrough contract')
    layout = dict(zip(CONTRACT_FIELDS, struct.unpack(f'<{len(CONTRACT_FIELDS)}I', data)))
    if layout['magic'] != CONTRACT_MAGIC or layout['version'] != 2:
        raise ValueError('Unsupported X-Processor Pro menu walkthrough contract')
    return layout


def choices(image, layout, address, *, include_values):
    """Static choices: lib/settings' {name, value, description} records, ended by a zero name, by index."""
    first = image.word(address + layout['choices'])
    if not first:
        return []
    options = []
    for index in range(MAX_CHOICES):
        record = first + index * layout['choice_size']
        name = image.word(record)
        if not name:
            return options
        if not include_values:
            options.append(dict(name=image.string(name), key=index, value=None))
            continue
        # The catalog stores the persisted uint32 word, including signed settings'
        # two's-complement encoding (MenuOption.value is uint32).
        value = image.word(record + layout['choice_value'])
        options.append(dict(name=image.string(name), key=index, value=value))
    raise ValueError(f'Unterminated menu choices at {first:#x}')


def items(image, owners, *, include_values=False):
    layout = image.contract()
    controls = mod_menu_control_rows.read(image, contract=False)
    bounds = [image.elf.get_symbol_by_name(name) for name in SETTINGS_BOUNDS]
    if not all(bounds):
        return {}
    start, end = (symbols[0]['st_value'] for symbols in bounds)
    if start == end:
        return {}
    if layout is None:
        raise ValueError('Menu items need lib/menu/xpp\'s walkthrough contract')
    if end < start or (end - start) % SETTING_SIZE:
        raise ValueError('Truncated X-Processor Pro menu settings')
    # The record's name is its declaration's macro argument; the item is named by its linked symbol.
    named = {}
    for symbol in image.elf.iter_symbols():
        if symbol.name in owners and symbol['st_info']['type'] == 'STT_OBJECT':
            named.setdefault(symbol['st_value'], []).append(symbol.name)
    result = {}
    for address, _, _ in struct.iter_unpack('<3I', image.elf.read(start, end - start)):
        names = named.get(address, [])
        if address in result or len(names) != 1:
            raise ValueError(f'Duplicate, unnamed or ambiguous menu item at {address:#x}')
        name = names[0]
        fields = {key: image.word(address + layout[key])
                  for key in ('parent', 'parent_item', 'label', 'page', 'open_page', 'activate', 'fn_action')}
        fields['key'] = struct.unpack('<i', struct.pack('<I', image.word(address + layout['key'])))[0]
        options = [] if image.word(address + layout['dynamic_choices']) else choices(image, layout, address, include_values=include_values)
        capacity = image.word(address + layout['choice_capacity']) or len(options)
        if len(options) > capacity:
            raise ValueError('Menu item choices exceed its capacity: ' + name)
        item = dict(fields, name=name, mod=owners[name], identity=owners[name] + '/' + name, address=address,
                    binding=0, event=0, input=0, q_assignable=0, choice_capacity=capacity,
                    choice_count=len(options) if options else capacity,
                    label_text=image.string(fields['label']) if fields['label'] else name,
                    options=[dict(name=o['name'], key=o['key'], value=o['value']) for o in options])
        interactive = item['page'] or item['activate'] or item['open_page'] or item['choice_capacity']
        item['surfaces'] = ['menu'] if interactive and (item['parent'] or item['parent_item']) else []
        if controls is not None and name in controls.names:
            stable, label = controls.names[name]
            item.update(name=stable, identity=owners[name] + '/' + stable, label_text=label or item['label_text'])
        elif controls is not None and name in controls.unused:
            item['surfaces'] = []       # this body has no such row
        result[address] = item
    return result


CAPACITY_SECTION = '.xpp.menu_capacity_layout'
CAPACITY_FIELDS = ('magic', 'version', 'entry_size', 'entry_count', 'entry_capacity', 'values',
                   'entries', 'pages', 'pool', 'layout_size', 'layout_rows', 'layout_count',
                   'row_size', 'row_page', 'layouts', 'item_size', 'item_value_resource',
                   'assignable', 'entry_exclusions', 'item_exclusions', 'item_choice_values', 'page_rows',
                   'entry_parent_item', 'dynamic_capacity', 'dynamic_item', 'dynamic_choices')
EXCLUDE_FN, EXCLUDE_Q = 1, 2   # xpp_menu_entries.h, XPP_MENU_EXCLUDE_*


def reachable_layout_count(image, layout):
    """Charge each reachable page layout once, independent of runtime visibility."""
    if not layout['layout_size']:
        if any(layout[key] for key in ('layout_rows', 'layout_count', 'row_size', 'row_page', 'layouts')):
            raise ValueError('Invalid disabled XPP menu layout capacity contract')
        return 0
    if (not layout['row_size'] or layout['layout_rows'] + 4 > layout['layout_size'] or
            layout['layout_count'] + 4 > layout['layout_size'] or layout['row_page'] + 4 > layout['row_size']):
        raise ValueError('Invalid XPP menu page layout capacity contract')
    roots = [symbol for symbol in image.elf.get_symbol_by_name('xpp_menu_layouts') or []
             if symbol['st_value']]
    counts = [symbol for symbol in image.elf.get_symbol_by_name('xpp_menu_layout_count') or []
              if symbol['st_value']]
    if not roots and not counts:
        return 0
    if not roots or not counts or len(roots) != 1 or len(counts) != 1:
        raise ValueError('Missing or ambiguous XPP menu layout declarations')
    count = image.word(counts[0]['st_value'])
    if count * layout['layout_size'] > roots[0]['st_size']:
        raise ValueError('Truncated XPP menu root layouts')
    pending = [roots[0]['st_value'] + index * layout['layout_size'] for index in range(count)]
    visited, pages = set(), set()
    while pending:
        address = pending.pop()
        if address in visited:
            continue
        visited.add(address)
        rows = image.word(address + layout['layout_rows'])
        count = image.word(address + layout['layout_count'])
        for index in range(count):
            page = image.word(rows + index * layout['row_size'] + layout['row_page'])
            if not page:
                continue
            pages.add(page)
            if len(pages) > layout['layouts']:
                raise ValueError(f'XPP menu layouts exceed compiled capacity: {len(pages)} > {layout["layouts"]}')
            pending.append(page)
    return len(pages)


def dynamic_row_slots(image, layout):
    """Pool slots dyn_prepare() may take for dynamic pages whose rows can show an item, besides the items' own
    choices: a label for each row, and one more for a row with choices. Which rows have them is a callback's answer.
    A page states the choices of items outside the item section, which `items` cannot find."""
    slots = 0
    for owners in image.elf.get_symbol_by_name('dyn_owners') or []:
        for owner in range(owners['st_value'], owners['st_value'] + owners['st_size'], 8):
            pages, count = image.word(owner), image.word(owner + 4)
            for index in range(image.word(count) if pages and count else 0):
                page = image.word(pages + 4 * index)
                if image.word(page + layout['dynamic_item']):
                    slots += 2 * image.word(page + layout['dynamic_capacity']) + image.word(page + layout['dynamic_choices'])
    return slots


def validate_capacity(image, found):
    """Refuse selections that can overflow the compiled engine's storage.

    Storage sizes come from the unloaded compiled contract, after the target header
    and generated layout header have been applied. Dynamic callbacks are never
    executed: their declared choice_capacity, clipped to the per-entry value
    limit, is a conservative pool reservation. Static choices use their actual count.
    A page opener with a value resource reserves one slot for its caption, and
    any other item with one but no choices a slot for its value.
    Items showing one value list (an item and those whose choice_values names
    it) share one reservation, the largest of theirs, as the engine allocates.
    Every non-page declaration is charged an entry, including dynamic-page rows
    and optional rows, so a build cannot rely on runtime omission for safety.
    Dynamic pages also take pool slots for the rows that can show an item.
    Every declaration that can be offered for a Fn button or the quick menu is
    charged one assignment value; past the limit a value would be a stock one.
    A page is charged every row declared on it, visible or not.
    """
    section = image.elf.get_section_by_name(CAPACITY_SECTION)
    if section is None:
        return  # Opt-in: targets with callback-driven dynamic pages use runtime enrollment.
    if section['sh_flags'] & 2:
        raise ValueError('XPP menu capacity contract must be unloaded')
    data = section.data()
    if len(data) != 4 * len(CAPACITY_FIELDS):
        raise ValueError('Invalid XPP menu capacity contract')
    layout = dict(zip(CAPACITY_FIELDS, struct.unpack(f'<{len(CAPACITY_FIELDS)}I', data)))
    if layout['magic'] != 0x4d435058 or layout['version'] != 7:
        raise ValueError('Unsupported XPP menu capacity contract')
    size = layout['entry_size']
    if not size or size % 4 or any(
            layout[field] + 4 > size for field in ('entry_count', 'entry_capacity', 'entry_exclusions', 'entry_parent_item')):
        raise ValueError('Invalid XPP menu entry capacity layout')
    caption = layout['item_value_resource']
    shared = layout['item_choice_values']
    if layout['item_size'] % 4 or any(field % 4 or field + 4 > layout['item_size']
                                      for field in (caption, layout['item_exclusions'], shared)):
        raise ValueError('Invalid XPP menu item capacity layout')

    limits = dict(items=layout['entries'], pages=layout['pages'], values=layout['pool'],
                  assignable=layout['assignable'])
    bounds = [image.elf.get_symbol_by_name(name) for name in
              ('__xpp_menu_entries_start', '__xpp_menu_entries_end')]
    if not all(bounds) or any(len(matches) != 1 for matches in bounds):
        raise ValueError('Missing XPP menu entry declaration bounds')
    start, end = (matches[0]['st_value'] for matches in bounds)
    if end < start or (end - start) % size:
        raise ValueError('Truncated XPP menu entry declarations')
    needed = dict(items=(end - start) // size, pages=0, values=0, assignable=0)
    rows = Counter(image.word(address + layout['entry_parent_item']) for address in range(start, end, size))
    rows.update(item['parent_item'] for item in found.values())
    for address in range(start, end, size):
        count = image.word(address + layout['entry_count'])
        capacity = image.word(address + layout['entry_capacity'])
        if not count or count > layout['values']:
            raise ValueError(f'XPP menu entry at {address:#x} exceeds value capacity {layout["values"]}')
        needed['values'] += max(count, min(capacity, layout['values']))
        needed['assignable'] += image.word(address + layout['entry_exclusions']) != EXCLUDE_FN | EXCLUDE_Q
    lists = {}
    for address, item in found.items():
        if (item['page'] or item['open_page']) and image.word(address + caption):
            needed['values'] += 1
        if item['page']:
            needed['pages'] += 1
            continue
        needed['items'] += 1
        options = item['options']
        count = len(options) if options else min(item['choice_capacity'], layout['values'])
        if count > layout['values']:
            raise ValueError(f'XPP menu item {item["name"]} exceeds value capacity {layout["values"]}: {count}')
        excluded = image.word(address + layout['item_exclusions'])
        needed['assignable'] += bool(not excluded & EXCLUDE_FN and (count or item['fn_action']) or
                                     not excluded & EXCLUDE_Q and count)
        if not count:
            needed['values'] += not item['open_page'] and image.word(address + caption) != 0
            continue
        values = image.word(address + shared) or address
        lists[values] = max(lists.get(values, 0), count)
    needed['values'] += sum(lists.values())
    needed['pages'] += reachable_layout_count(image, layout)
    needed['values'] += dynamic_row_slots(image, layout)
    for kind in ('items', 'pages', 'values', 'assignable'):
        if needed[kind] > limits[kind]:
            raise ValueError(f'XPP menu {kind} exceed compiled capacity: {needed[kind]} > {limits[kind]}')
    if not layout['layout_size']:       # a page layout moves rows between pages
        for address, item in found.items():
            if item['page'] and rows[address] > layout['page_rows']:
                raise ValueError(f'XPP menu page {item["name"]} exceeds its compiled rows: '
                                 f'{rows[address]} > {layout["page_rows"]}')


def choice_options(image, found):
    """Narrow each dynamic chooser that declares X70_MENU_CHOICE_KEYS to the options it commits.

    A dynamic chooser's capacity is its row pool; a paged list also holds PREV and NEXT rows there, which
    turn pages and commit nothing. Its declared keys are the choice indices that commit a value: the
    first `count` rows, each below the capacity. Other items keep their capacity as their options."""
    from types import SimpleNamespace
    from decomp.tools.mod_menu_choice_keys import inspect as choice_keys
    for address, keys in choice_keys(SimpleNamespace(elf=image.elf, items=found)).items():
        item = found[address]
        if item['options']:
            raise ValueError('Choice keys narrow only a dynamic chooser: ' + item['name'])
        if keys != list(range(len(keys))):
            raise ValueError('A chooser\'s committing choices must be its first rows: ' + item['name'])
        item['choice_count'] = len(keys)


def choice_sets(image, found):
    """{item: the item whose choices it shows}, by identity, for every item with choices.

    `.choice_values` names the declaration of a shared catalog, as on the X70: the engine refuses one with other
    choices. So a choice used through any of its rows is used. Rows of different capacities (they may still share
    the slots) stay on their own, and so does every row of an image without the capacity contract."""
    section = image.elf.get_section_by_name(CAPACITY_SECTION)
    shared = None if section is None else dict(
        zip(CAPACITY_FIELDS, struct.unpack(f'<{len(CAPACITY_FIELDS)}I', section.data())))['item_choice_values']
    result = {}
    for address, item in found.items():
        if not item['choice_count']:
            continue
        owner = found.get(image.word(address + shared) if shared is not None else 0)
        if owner is None or owner['choice_count'] != item['choice_count']:
            owner = item
        result[item['identity']] = owner['identity']
    return result


def declared_tree(manifest, declarations):
    """The generated menu tree (`FM_MENU` declarations), or None for an image without lib/menu-tree, which
    serves it. `declarations` is the declaration generator's metadata, as the arm32 manifest reads it."""
    if not any(row['name'] == 'lib-menu-tree' for row in manifest.get('mods', ())):
        return None
    if declarations is None:
        raise ValueError('Rebuild mods: declared menu-tree catalog is missing')
    return declarations['menu_tree']


def row_owners(owners, declarations):
    """`owners` with each generated row under the mod that declared it: the rows' symbols lie in lib/menu-tree."""
    declared = (declarations or {}).get('owners', {})
    return {**owners, **{name: owner for name, owner in declared.items() if name in owners}}


def inspect(build, manifest, elf_bytes, owners, *, include_values=False, declarations=None):
    """The manifest document; `owners` maps each defined symbol to its mod (or lib-NAME)."""
    image = Image(elf_bytes)
    artifacts, memory = [], []
    for region in manifest['regions']:
        if 'file' not in region:   # uninitialized storage the card does not carry
            continue
        raw = (build / region['file']).read_bytes()
        digest = hashlib.sha256(raw).hexdigest()
        if len(raw) != region['size'] or digest != region['sha256']:
            raise ValueError('Mod region bytes differ from the manifest: ' + region['file'])
        artifacts.append(dict(file=region['file'], size=len(raw), sha256=digest))
        memory.append(dict(address=int(region['address'], 16), size=len(raw), file=region['file'], offset=0))
    symbols = {symbol.name: dict(address=symbol['st_value'], size=symbol['st_size'])
               for symbol in image.elf.iter_symbols()
               if symbol.name and symbol['st_shndx'] != 'SHN_UNDEF'}
    constants = {}
    for symbol in image.elf.iter_symbols():
        if (not symbol.name or symbol['st_info']['type'] != 'STT_OBJECT'
                or type(symbol['st_shndx']) is not int):
            continue
        section = image.elf.get_section(symbol['st_shndx'])
        if section.name != '.x70mod.walkthrough_owner_layout':
            continue
        if symbol['st_size'] != 4 or section['sh_flags'] & 2:
            raise ValueError('Owner layout constant must be an unloaded u32: ' + symbol.name)
        if symbol.name in constants:
            raise ValueError('Ambiguous owner layout constant: ' + symbol.name)
        offset = symbol['st_value'] - section['sh_addr']
        constants[symbol.name] = struct.unpack_from('<I', section.data(), offset)[0]
    found = items(image, row_owners(owners, declarations), include_values=include_values)
    mod_menu_control_rows.publish_names(mod_menu_control_rows.read(image, contract=False), symbols, constants)
    validate_capacity(image, found)
    choice_options(image, found)
    mod_menu_tree.validate(found, max_depth=4)
    requirements = sorted(('menu', item['identity']) for item in found.values() if item['surfaces'])
    option_requirements = sorted((item['identity'], index) for item in found.values() if item['surfaces']
                                 for index in range(item['choice_count']))
    document = {
        '$schema': SCHEMA_URI, 'schema': 1, 'firmware_id': manifest['target'],
        'firmware_sha256': manifest['firmware_sha256'], 'elf_sha256': hashlib.sha256(elf_bytes).hexdigest(),
        'artifacts': artifacts, 'items': list(found.values()), 'symbols': symbols, 'memory': memory,
        'owner_constants': constants,
        'walkthrough': dict(menu=None, qfn=None, binding=None, canvas=None, choice_sets=choice_sets(image, found),
                            binding_choices={},
                            action_choice_owners={}, qfn_action_bindings=[],
                            canvas_hosts={}, requirements=requirements, option_requirements=option_requirements,
                            screen_requirements=[]),
    }
    tree = declared_tree(manifest, declarations)
    if tree is not None:
        document['menu_tree'] = tree
    document = json.loads(json.dumps(document))
    validate(document)
    return document


def write(build, manifest, elf_bytes, owners, *, include_values=False, declarations=None):
    """Write the document beside the image manifest and reference it from `manifest`."""
    document = inspect(build, manifest, elf_bytes, owners, include_values=include_values, declarations=declarations)
    data = (json.dumps(document, indent=2) + '\n').encode()
    (build / FILE).write_bytes(data)
    manifest['menu_manifest'] = dict(file=FILE, sha256=hashlib.sha256(data).hexdigest())

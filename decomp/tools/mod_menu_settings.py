"""Validate menu settings metadata and size value tables from compiler layouts."""
import struct
from decomp.tools.mod_elf import load_elf

SECTION = '.x70mod.menu_settings_layout'
MAGIC = 0x58534d54
FIELDS = ('magic', 'version', 'declaration_size', 'binding_size', 'item', 'binding',
          'name', 'child_size', 'record_size', 'id_count', 'item_size', 'parent', 'key', 'parent_item')


class DeclarationError(ValueError):
    pass


def check_parent_keys(rows):
    """Reject linked siblings, including hidden rows, before guest execution."""
    siblings = {}
    for row in rows:
        parent, parent_item = row['parent'], row['parent_item']
        if parent and parent_item:
            raise DeclarationError(f"{row['name']} (mod {row['mod']}): both parent and parent_item")
        if not parent and not parent_item:
            continue # Standalone pages have no sibling key until an alias opens them.
        owner = ('stock node', parent) if parent else ('parent_item', parent_item)
        identity = (owner, row['key'])
        previous = siblings.get(identity)
        if previous:
            raise DeclarationError(
                f"duplicate .key {row['key']:#x} in {owner[0]} {owner[1]:#x}: "
                f"{previous['name']} (mod {previous['mod']}) and {row['name']} (mod {row['mod']})")
        siblings[identity] = row


def plan(contract, declarations, item_addresses, choices):
    if len(contract) != 4 * len(FIELDS):
        raise DeclarationError('menu settings layout contract size differs')
    layout = dict(zip(FIELDS, struct.unpack('<14I', contract)))
    if layout['magic'] != MAGIC or layout['version'] != 2:
        raise DeclarationError('unsupported menu settings layout contract')
    width = layout['declaration_size']
    if not width or width % 4 or len(declarations) % width:
        raise DeclarationError('menu settings declaration size differs')
    for field in ('item', 'binding', 'name'):
        if layout[field] % 4 or layout[field] + 4 > width:
            raise DeclarationError('invalid menu settings field offset: ' + field)
    if not layout['item_size'] or layout['item_size'] % 4:
        raise DeclarationError('invalid menu item size')
    for field in ('parent', 'key', 'parent_item'):
        if layout[field] % 4 or layout[field] + 4 > layout['item_size']:
            raise DeclarationError('invalid menu parent/key field offset: ' + field)
    if not all(layout[k] and not layout[k] % 4 for k in ('binding_size', 'child_size', 'record_size')):
        raise DeclarationError('invalid menu settings storage sizes')
    if len(item_addresses) > layout['id_count']:
        raise DeclarationError('menu declarations exceed the private setting-id namespace')
    if len(item_addresses) != len(choices):
        raise DeclarationError('menu choice-capacity metadata differs from item declarations')
    owners, bindings = {}, set()
    for offset in range(0, len(declarations), width):
        def word(field):
            return struct.unpack_from('<I', declarations, offset + layout[field])[0]
        item, binding, name = word('item'), word('binding'), word('name')
        if item not in item_addresses or item in owners:
            raise DeclarationError('menu settings metadata has an unknown/duplicate item')
        if not binding or binding % 4 or binding in bindings or not name:
            raise DeclarationError('menu settings metadata has invalid/duplicate storage or identity')
        owners[item] = dict(binding=binding, name_address=name)
        bindings.add(binding)
    if len(owners) != len(item_addresses):
        raise DeclarationError('every linked menu declaration must own settings metadata')
    child_offset = record_offset = 0
    items = []
    spare = []
    for index, (address, choice) in enumerate(zip(item_addresses, choices)):
        records = choice['choice_entries'] + 1
        capacity = records + 1
        owner = choice.get('storage_owner', index)
        if not choice.get('values', True):
            # A page, custom screen or alias opener: lib/menu never points a
            # node at value records, so it owns none. Capacity 1 leaves no
            # selectable child for the choice-index read.
            items.append(dict(name=choice['name'], capacity=1, storage_owner=index))
            spare.append(items[-1])
            continue
        items.append(dict(name=choice['name'], capacity=capacity, storage_owner=owner))
        if owner != index: continue
        items[-1].update(children_offset=child_offset, records_offset=record_offset)
        child_offset += capacity * layout['child_size']
        record_offset += records * layout['record_size']
    if spare:
        # Those rows share one child and one record that no owner uses, so
        # an accessor that reaches them cannot write another row's values.
        for item in spare:
            item.update(children_offset=child_offset, records_offset=record_offset)
        child_offset += layout['child_size']
        record_offset += layout['record_size']
    for item in items:
        owner=items[item['storage_owner']]
        item.update(children_offset=owner['children_offset'],records_offset=owner['records_offset'])
    return dict(children_bytes=child_offset, records_bytes=record_offset,
                binding_bytes=len(items) * layout['binding_size'],
                metadata_bytes=len(declarations), items=items)


def inspect(data, menu_text, definitions):
    elf = load_elf(data)
    contract = elf.get_section_by_name(SECTION)
    empty = dict(children_bytes=0, records_bytes=0, binding_bytes=0, metadata_bytes=0, items=[])
    if contract is None or not contract['sh_size']:
        return empty # Old menu frontend, before values.c is linked.
    if elf.elfclass != 32 or not elf.little_endian or contract['sh_flags'] & 2:
        raise DeclarationError('menu settings require an unloaded 32-bit little-endian layout contract')
    symbols = {s.name: s['st_value'] for s in elf.iter_symbols()}
    def read(address, size):
        data = elf.read(address, size)
        if data is not None:
            return data
        raise DeclarationError('unreadable menu settings metadata at ' + hex(address))
    start, end = symbols['__x70_menu_settings_start'], symbols['__x70_menu_settings_end']
    items_start, items_end = symbols['__x70_menu_items_start'], symbols['__x70_menu_items_end']
    width = menu_text['item_size']
    addresses = list(range(items_start, items_end, width)) if width else []
    result = plan(contract.data(), read(start, end - start), addresses, menu_text['items'])
    layout = dict(zip(FIELDS, struct.unpack('<14I', contract.data())))
    if layout['item_size'] != width:
        raise DeclarationError('menu item size differs between compiler contracts')
    rows = []
    for address, choice in zip(addresses, menu_text['items']):
        name = choice['name']
        if name not in definitions:
            raise DeclarationError('menu declaration lacks mod ownership: ' + name)
        record = read(address, width)
        rows.append(dict(name=name, mod=definitions[name]['mod'],
            parent=struct.unpack_from('<I', record, layout['parent'])[0],
            key=struct.unpack_from('<i', record, layout['key'])[0],
            parent_item=struct.unpack_from('<I', record, layout['parent_item'])[0]))
    check_parent_keys(rows)
    return result

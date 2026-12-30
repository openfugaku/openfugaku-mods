"""Validate declared native assignment receivers and their real menu rows."""
import struct

from decomp.mods.lib.actions.fm_declarations import FIRST as FM_ID_MOD_FIRST
from decomp.tools.mod_action_layout import inspect as declared_action_layout

SECTION = '.x70mod.qfn_action_bindings'


def _read(inventory, address, size):
    data = inventory.elf.read(address, size)
    if data is None or len(data) != size:
        raise ValueError('Declared Q/Fn metadata escapes the linked ELF')
    return data


def _word(inventory, address):
    return struct.unpack('<I', _read(inventory, address, 4))[0]


def _text(inventory, address):
    result = bytearray()
    for offset in range(64):
        value = _read(inventory, address + offset, 1)
        if value == b'\0':
            return result.decode('utf-8')
        result.extend(value)
    raise ValueError('Declared Q/Fn action name exceeds its saved-name limit')


def inspect(inventory):
    section = inventory.elf.get_section_by_name(SECTION)
    if section is None or not section['sh_size']:
        return []
    data = section.data()
    if section['sh_flags'] & 2 or section['sh_size'] % 20 or len(data) != section['sh_size']:
        raise ValueError('Declared Q/Fn receivers require unloaded five-word metadata')
    offsets = declared_action_layout(inventory.elf)
    required = {'name', 'assign', 'run', 'choice_count', 'count', 'option_limit'}
    if not required <= offsets.keys():
        raise ValueError('Declared Q/Fn action layout is incomplete')
    tables = {name: inventory.symbols.get(name) for name in
              ('FM_modActions', 'FM_modActionNames', 'FM_modActionCount')}
    if any(value is None for value in tables.values()):
        raise ValueError('Declared Q/Fn receivers have no action registry')
    count = struct.unpack('<H', _read(inventory, tables['FM_modActionCount'], 2))[0]
    if count > 0xc000:
        raise ValueError('Declared Q/Fn action table exceeds the action id range')
    projected = {}
    for component in [*inventory.manifest.get('mods', []), *inventory.manifest.get('libs', [])]:
        values = (component.get('assets') or {}).get('record_actions')
        if values is not None:
            if projected:
                raise ValueError('Duplicate declared menu action metadata')
            projected = values
    rows = {}
    for name, action_id in projected.items():
        if type(action_id) is not int or not FM_ID_MOD_FIRST <= action_id < FM_ID_MOD_FIRST + count:
            raise ValueError('Projected row names an unknown declared action')
        address = inventory.symbols.get(name)
        if address in inventory.items:
            rows.setdefault(action_id, []).append(address)
    result, owners, bindings, ids, names = [], set(), set(), set(), set()
    for owner, binding, action_id, assignments, capacity in struct.iter_unpack('<5I', data):
        if (not owner or not binding or owner in owners or binding in bindings or action_id in ids
                or not FM_ID_MOD_FIRST <= action_id < FM_ID_MOD_FIRST + count):
            raise ValueError('Duplicate or invalid declared Q/Fn receiver identity')
        declaration = _word(inventory, tables['FM_modActions'] + 4 * (action_id - FM_ID_MOD_FIRST))
        declared_name = _word(inventory, tables['FM_modActionNames'] + 4 * (action_id - FM_ID_MOD_FIRST))
        saved_name = _word(inventory, declaration + offsets['name'])
        name = _text(inventory, saved_name or declared_name)
        mask = _word(inventory, declaration + offsets['assign'])
        command = bool(_word(inventory, declaration + offsets['run']))
        dynamic = bool(_word(inventory, declaration + offsets['count']))
        choice_count = _word(inventory, declaration + offsets['choice_count'])
        option_limit = _word(inventory, declaration + offsets['option_limit'])
        expected_capacity = 0 if command else (option_limit or 999) if dynamic else choice_count
        if (not name or name in names or assignments != mask or assignments & ~7
                or not assignments & 3 or capacity != expected_capacity
                or (command and assignments & 1)):
            raise ValueError('Declared Q/Fn receiver differs from its action declaration')
        menu_owners = rows.get(action_id, [])
        for address in menu_owners:
            item = inventory.items[address]
            if item['choice_capacity'] != capacity:
                raise ValueError('Declared Q/Fn popup capacity differs from its menu row')
        owners.add(owner); bindings.add(binding); ids.add(action_id); names.add(name)
        result.append(dict(owner=owner, binding=binding, action_id=action_id, name=name,
                           assignments=assignments, choice_capacity=capacity, menu_owners=menu_owners))
    return result

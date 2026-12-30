"""Compiler-owned semantic keys for bounded choice projections."""
import struct

SECTION = '.x70mod.walkthrough_choice_keys'


def inspect(inventory):
    section = inventory.elf.get_section_by_name(SECTION)
    if section is None or not section['sh_size']:
        return {}
    data = section.data()
    if section['sh_flags'] & 2 or len(data) != section['sh_size'] or len(data) % 4:
        raise ValueError('Choice keys require unloaded word metadata')
    words = struct.unpack('<' + 'I' * (len(data) // 4), data)
    result, offset = {}, 0
    while offset < len(words):
        if offset + 2 > len(words):
            raise ValueError('Truncated choice key header')
        owner, count = words[offset:offset + 2]
        offset += 2
        item = inventory.items.get(owner)
        if (owner in result or item is None or not 0 < count <= item['choice_capacity']
                or offset + count > len(words)):
            raise ValueError('Invalid or duplicate choice key owner/capacity')
        keys = list(words[offset:offset + count])
        if len(set(keys)) != count or any(key >= 0x7ffffffd for key in keys):
            raise ValueError('Choice keys overlap or name reserved values')
        result[owner] = keys
        offset += count
    return result

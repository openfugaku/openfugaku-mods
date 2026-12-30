"""Validate unloaded contracts for computed actions sharing real choice rows."""
import struct

from decomp.mods.lib.actions.fm_declarations import FIRST
from decomp.tools.mod_action_layout import inspect as action_layout

SECTION = '.x70mod.walkthrough_action_choices'


def inspect(inventory):
    section = inventory.elf.get_section_by_name(SECTION)
    if section is None or not section['sh_size']:
        return {}
    data = section.data()
    if section['sh_flags'] & 2 or len(data) != section['sh_size'] or len(data) % 8:
        raise ValueError('Action choice owners require unloaded two-word metadata')
    layout = action_layout(inventory.elf)

    def word(address, size=4):
        value = inventory.elf.read(address, size)
        if value is None or len(value) != size:
            raise ValueError('Action choice owner escapes its linked action table')
        return int.from_bytes(value, 'little')

    count_at = inventory.symbols.get('FM_modActionCount')
    actions_at = inventory.symbols.get('FM_modActions')
    if count_at is None or actions_at is None:
        raise ValueError('Action choice owners have no declared action registry')
    count = word(count_at, 2)
    result = {}
    for action, owner in struct.iter_unpack('<II', data):
        if action in result or not FIRST <= action < FIRST + count:
            raise ValueError('Duplicate or unknown action choice owner identity')
        item = inventory.items.get(owner)
        if item is None or not item['choice_capacity']:
            raise ValueError('Action choice owner is not a linked choice row')
        declaration = word(actions_at + 4 * (action - FIRST))
        if word(declaration + layout['run']):
            raise ValueError('A command cannot name an option choice owner')
        if not (word(declaration + layout['count'])
                or word(declaration + layout['choice_count'])):
            raise ValueError('Action choice owner names an action without options')
        result[action] = owner
    return result

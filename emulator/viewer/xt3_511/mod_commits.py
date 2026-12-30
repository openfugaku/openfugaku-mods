"""Mod-row commits on the X-T3 Focal page, observed on the CPU.

The page applies a mod row's choice with `xpp_menu_property_choose(property, key)`
(lib/focal/xpp-menu-model/choices.c), the lib/menu/xpp call that sets, commits and saves it.
An instruction point on its entry reads the property and key the CPU passes. The engine's
walkthrough contract (the unloaded `.xpp.menu_walkthrough_layout` section of mods.elf) says where
`items[]` and its first entry index lie, so the property names the declared item. The call counts
an accepted commit in `xpp_menu_commits`: a press records the item only when that count moved by
one with a single call in the same press.

Observation only: registers and guest memory are read, never written, and no callback runs.
"""
import json
import struct

from decomp.tools.mod_menu_manifest_xpp import CONTRACT_SECTION, contract

ENTRY = 'xpp_menu_property_choose'
COMMITS = 'xpp_menu_commits'
# A build without the property call (the X-T4's stock popup) counts its commits in the engine's file-local
# `commit_value(e)`, the one point where MENU/OK accepts entry e's value; r0 is the entry index.
FALLBACK = 'commit_value'
FALLBACK_SOURCE = 'menu_entries.c'
# lib/menu/xpp/menu_entries.c: XPP_MENU_ENTRY_PROPERTY; entry e's property is ENTRY_PROPERTY + 2e.
ENTRY_PROPERTY = 0x7f01


class ModCommits:
    """Where the call is, and the declared items its property can name."""

    def __init__(self, layout, items, entry, commits, call=ENTRY):
        self.layout, self.entry, self.commits, self.call = layout, entry, commits, call
        self.items = {item['address']: item for item in items}

    @classmethod
    def from_card(cls, card):
        """None when the build links no lib/menu/xpp commit counter; the property call is the hook when linked,
        else the engine's `commit_value` (a build with the counter but no resolvable hook is an error)."""
        if COMMITS not in card.symbols:
            return None
        from elftools.elf.elffile import ELFFile
        with (card.build / 'mods.elf').open('rb') as stream:
            section = ELFFile(stream).get_section_by_name(CONTRACT_SECTION)
            if section is None or section['sh_flags'] & 2:
                raise ValueError('The build has no unloaded ' + CONTRACT_SECTION)
            layout = contract(section.data())
        items = json.loads((card.build / 'menu-manifest.json').read_text())['items']
        if ENTRY in card.symbols:
            return cls(layout, items, card.symbols[ENTRY], card.symbols[COMMITS])
        from .static_symbols import local_symbols
        found = local_symbols(card.build / 'mods.elf', {(FALLBACK_SOURCE, FALLBACK)})
        return cls(layout, items, found[FALLBACK_SOURCE, FALLBACK][0] & ~1, card.symbols[COMMITS], FALLBACK)

    def item(self, prop, read):
        """The declared item whose engine entry has property `prop`, or None (a stock entry, or none)."""
        def word(address):
            return struct.unpack('<I', bytes(read(address, 4)))[0]
        offset = prop - ENTRY_PROPERTY
        if offset < 0 or offset & 1:
            return None
        return self.item_entry(offset // 2, read)

    def item_entry(self, entry, read):
        """The declared item of engine entry `entry`, or None (a stock entry, or past the entries)."""
        def word(address):
            return struct.unpack('<I', bytes(read(address, 4)))[0]
        first, total = word(self.layout['first_item']), word(self.layout['entries'])
        if not first <= entry < total:
            return None
        return self.items.get(word(self.layout['items'] + 4 * (entry - first)))

"""xpp-icons' located X-Processor 4 binding (xp4/icons.S) on every body that selects it: each site
icons.S names is a located row of the body's mod-symbol fact in the getters' unit and holds the
stock word icons.S expects there, with the bound the target declares (icon_stock_bound) and the
second table at the located icon_last_table. No build and no firmware execution."""
import json
import re
import struct

import pytest

from tools import firmware_registry as registry, stock_facts

LIB = registry.ROOT / 'decomp/mods/lib/xpp-icons'
ICONS_S = (LIB / 'xp4/icons.S').read_text()
# (getter, the register its +0x28/+0x2c pair loads the second table into), as icons.S declares them.
GETTERS = tuple((name, int(rt)) for name, rt in re.findall(r'^\s+getter (\w+), (\d+)$', ICONS_S, re.M))
CALLERS = {name: int(rd) for name, rd in re.findall(r'^\s+bound (icon_id_bound_\w+), (\d+)$', ICONS_S, re.M)}
# Bodies whose names are in the target file, not in located facts. Their getters are in a decoded DAT
# stream the registry does not map as a unit: (stream, the address the overlay loads it at).
HAND_TARGETS = {'xe4-201': ('stream-00aa0274', 0x3a52000)}
BODIES = json.loads((LIB / 'xp4/lib.json').read_text())['targets']


def target(firmware):
    return json.loads((registry.ROOT / f'decomp/mods/targets/{firmware}.json').read_text())


def rows(firmware):
    """The located rows, or a hand-qualified target's own symbols (X-E4) in the stream that holds them."""
    declared = target(firmware)
    if firmware in HAND_TARGETS:
        return {name: dict(address=int(value, 16), unit=HAND_TARGETS[firmware][0])
                for name, value in declared['symbols'].items()}
    facts = stock_facts.target_file(declared, 'symbol_map')
    return json.loads(facts.read_text())['facts']['mod_symbols']['value']['symbols']


def movw(word):
    """(cond, opcode, rd, imm16) of an A32 movw/movt word."""
    return word >> 28, (word >> 20) & 0xff, (word >> 12) & 15, ((word >> 4) & 0xf000) | (word & 0xfff)


def unit_word(firmware, unit):
    try:
        entry = registry.load(firmware)
        if firmware in HAND_TARGETS:
            stream, base = HAND_TARGETS[firmware]
            regions = [(base, (registry.path(entry, 'mapped') / f'{stream}.bin').read_bytes())]
        else:
            regions = list(registry.regions(entry, unit))
    except (OSError, KeyError, ValueError, registry.RegistryError) as error:
        pytest.skip(f'{firmware} {unit} not materialized: {error}')

    def word(address):
        for base, data in regions:
            if base <= address < base + len(data):
                return struct.unpack_from('<I', data, address - base)[0]
        raise KeyError(f'{address:#x} is not in {unit}')
    return word


def test_the_located_bodies_select_the_binding():
    assert BODIES == ['xt4-212', 'xs10-311', 'xe4-201']
    selection = json.loads((LIB / 'lib.json').read_text())['target_libs']
    assert all(selection[firmware] == ['xpp-icons/xp4'] for firmware in BODIES)


@pytest.mark.parametrize('firmware', BODIES)
def test_icons_s_names_located_rows(firmware):
    located = rows(firmware)
    assert [name for name, _ in GETTERS] == ['icon_width', 'icon_height', 'icon_kind', 'icon_data']
    assert len(CALLERS) == 10
    names = [name for name, _ in GETTERS] + list(CALLERS) + ['icon_table', 'icon_last_table']
    if firmware in HAND_TARGETS:
        assert not set(names) - set(located)
        return
    for name in names:
        assert located[name]['locator'] == 'xp4_sibling_units', name
    units = {located[name]['unit'] for name, _ in GETTERS} | {located[name]['unit'] for name in CALLERS}
    assert len(units) == 1 and units <= set(target(firmware)['stock_units']), units


@pytest.mark.parametrize('firmware', BODIES)
def test_the_unit_sites_are_the_stock_bound_and_table_words(firmware):
    """Every site the library patches holds the stock word icons.S expects."""
    located = rows(firmware)
    bound = int(target(firmware)['icon_stock_bound'], 16)
    word = unit_word(firmware, located['icon_width']['unit'])
    last = located['icon_last_table']['address']
    for name, rt in GETTERS:
        getter = located[name]['address']
        assert word(getter) == 0xe52db004, name
        assert movw(word(getter + 0x0c)) == (0xe, 0x30, 2, bound), name
        assert movw(word(getter + 0x28)) == (0x8, 0x30, rt, last & 0xffff), name
        assert movw(word(getter + 0x2c)) == (0x8, 0x34, rt, last >> 16), name
    for name, rd in CALLERS.items():
        assert movw(word(located[name]['address'])) == (0xe, 0x30, rd, bound), name

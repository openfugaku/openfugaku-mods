"""xpp-icons on the X-T3 5.11: build-level checks (no firmware execution). The word records must
raise every reader's bound and point the getters' second table at xpp_icon_table, and the table's
head must restate the stock second table (icon_last_table) so stock ids resolve as before."""
import json
import struct

import pytest

from tools import firmware_registry as registry
from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
from decomp.tools.ninja_graph import write_if_changed

FIRMWARE = 'xt3-511'
LIB = registry.ROOT / 'decomp/mods/lib/xpp-icons'
SYMBOLS = {k: int(v, 16) for k, v in
           json.loads((registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json').read_text())['symbols'].items()}
# (getter, the register its +0x28/+0x2c pair loads the second table into)
GETTERS = (('icon_width', 1), ('icon_height', 2), ('icon_kind', 2), ('icon_data', 2))
CALLERS = {name: (2 if name.endswith('36d09b4') else 3) for name in SYMBOLS if name.startswith('icon_id_bound_')}
STOCK_BOUND, STOCK_LAST = 0xce6, 0xcdc

MOD = r"""
#include "xpp_icons.h"
extern const unsigned char a_gvff[];
const unsigned char a_gvff[4] = { 1, 2, 3, 4 };
XPP_ICON(a_icon, 36, 36, a_gvff);
XPP_ICON(b_icon, 80, 48, a_gvff);
__attribute__((section(".xpp.menu_entries.icon_test"), used)) const unsigned int icon_words[2] = {
    XPP_ICON_WORD(a_icon), XPP_ICON_WORD(b_icon) };
"""


def movw(word):
    """(cond, opcode, rd, imm16) of an A32 movw/movt word."""
    return word >> 28, (word >> 20) & 0xff, (word >> 12) & 15, ((word >> 4) & 0xf000) | (word & 0xfff)


def image():
    directory = LIB / 'out/tests/xpp-icons-xt3/icon-test'
    directory.mkdir(parents=True, exist_ok=True)
    write_if_changed(directory / 'icons.c', MOD)
    write_if_changed(directory / 'mod.json', json.dumps(dict(
        name='icon-test', targets=[FIRMWARE], sources=['icons.c'], libs=['xpp-icons'])))
    try:
        generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(
            specs=(directory,), region='located-0', mode='image', nonce=None, target=FIRMWARE,
            layout_strict=True, library_root=mod_sd_card_a7.LIBS))
        return generation, json.loads((generation / 'manifest.json').read_text())
    except (OSError, KeyError) as error:
        pytest.skip(str(error))


def test_the_arena_sites_are_the_stock_bound_and_table_words():
    """Every site the library patches holds the stock word icons.S expects (static, from the
    image's overlay arena through the registered firmware's loader inputs)."""
    from tools.firmware_registry import load, path
    arena = sorted(path(load(FIRMWARE), 'mapped').glob('loader-inputs/*/loader-overlays.bin'))
    if not arena:
        pytest.skip('X-T3 overlay arena not materialized')
    data, base = arena[0].read_bytes(), 0x33b1000
    word = lambda address: struct.unpack_from('<I', data, address - base)[0]
    for name, rt in GETTERS:
        getter = SYMBOLS[name]
        assert word(getter) == 0xe52db004, name
        assert movw(word(getter + 0x0c)) == (0xe, 0x30, 2, STOCK_BOUND), name
        assert movw(word(getter + 0x28)) == (0x8, 0x30, rt, SYMBOLS['icon_last_table'] & 0xffff), name
        assert movw(word(getter + 0x2c)) == (0x8, 0x34, rt, SYMBOLS['icon_last_table'] >> 16), name
    assert len(CALLERS) == 10
    for name, rd in CALLERS.items():
        assert movw(word(SYMBOLS[name])) == (0xe, 0x30, rd, STOCK_BOUND), name


def test_patches_raise_the_bound_and_point_the_getters_at_the_mod_table():
    generation, manifest = image()
    words = {int(w['address'], 16): int(w['new'], 16) for w in manifest['words'] if w['kind'] == 'word'}
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    table, last = symbols['xpp_icon_table'], STOCK_BOUND + 2       # the test mod's two icons
    for name, rt in GETTERS:
        getter = SYMBOLS[name]
        assert movw(words[getter + 0x0c]) == (0xe, 0x30, 2, last), name
        assert movw(words[getter + 0x28]) == (0x8, 0x30, rt, table & 0xffff), name
        assert movw(words[getter + 0x2c]) == (0x8, 0x34, rt, table >> 16), name
    for name, rd in CALLERS.items():
        assert movw(words[SYMBOLS[name]]) == (0xe, 0x30, rd, last), name
    head = STOCK_BOUND - STOCK_LAST + 1
    assert symbols['__xpp_icons_start'] == table + head * 12
    assert symbols['a_icon'] == table + head * 12 and symbols['b_icon'] == table + (head + 1) * 12
    region, = [r for r in manifest['regions'] if int(r['address'], 16) <= table < int(r['address'], 16) + r['size']]
    data, base = (generation / region['file']).read_bytes(), int(region['address'], 16)
    assert struct.unpack_from('<HHII', data, table - base) == (20, 24, 1, SYMBOLS['icon_last_gvff'])
    assert data[table + 12 - base:table + head * 12 - base] == bytes((head - 1) * 12)
    assert struct.unpack_from('<HHII', data, symbols['a_icon'] - base) == (36, 36, 1, symbols['a_gvff'])
    assert struct.unpack_from('<2I', data, symbols['icon_words'] - base) == (0xff000ce7, 0xff000ce8)

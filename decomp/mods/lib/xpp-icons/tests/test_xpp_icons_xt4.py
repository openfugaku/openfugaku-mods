"""xpp-icons on the X-T4 2.12: a build-level check (no firmware execution). The located binding
(xp4/icons.S) raises every reader's bound and points the getters' second table at
xpp_icon_table, whose head (xp4/head.py) restates the stock 0xe84 record. The sites themselves
are checked for every located body in test_xpp_icons_xp4.py."""
import json
import re
import struct

import pytest

from tools import firmware_registry as registry
from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
from decomp.tools.ninja_graph import write_if_changed
from tools import stock_facts

FIRMWARE = 'xt4-212'
LIB = registry.ROOT / 'decomp/mods/lib/xpp-icons'
ROWS = json.loads(stock_facts.firmware_file(registry.load('xt4-212'), 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
ICONS_S = (LIB / 'xp4/icons.S').read_text()
# (getter, the register its +0x28/+0x2c pair loads the second table into), as icons.S declares them.
GETTERS = tuple((name, int(rt)) for name, rt in re.findall(r'^\s+getter (\w+), (\d+)$', ICONS_S, re.M))
CALLERS = {name: int(rd) for name, rd in re.findall(r'^\s+bound (icon_id_bound_\w+), (\d+)$', ICONS_S, re.M)}
STOCK_BOUND = int(json.loads((registry.ROOT / 'decomp/mods/targets/xt4-212.json').read_text())['icon_stock_bound'], 16)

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
    directory = LIB / 'out/tests/xpp-icons-xt4/icon-test'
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


def test_patches_raise_the_bound_and_point_the_getters_at_the_mod_table():
    generation, manifest = image()
    words = {int(w['address'], 16): int(w['new'], 16) for w in manifest['words'] if w['kind'] == 'word'}
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    table, last = symbols['xpp_icon_table'], STOCK_BOUND + 2       # the test mod's two icons
    for name, rt in GETTERS:
        getter = ROWS[name]['address']
        assert movw(words[getter + 0x0c]) == (0xe, 0x30, 2, last), name
        assert movw(words[getter + 0x28]) == (0x8, 0x30, rt, table & 0xffff), name
        assert movw(words[getter + 0x2c]) == (0x8, 0x34, rt, table >> 16), name
    for name, rd in CALLERS.items():
        assert movw(words[ROWS[name]['address']]) == (0xe, 0x30, rd, last), name
    assert symbols['__xpp_icons_start'] == table + 12
    assert symbols['a_icon'] == table + 12 and symbols['b_icon'] == table + 24
    region, = [r for r in manifest['regions'] if int(r['address'], 16) <= table < int(r['address'], 16) + r['size']]
    data, base = (generation / region['file']).read_bytes(), int(region['address'], 16)
    width, height, kind, gvff = struct.unpack_from('<HHII', data, table - base)
    assert (width, height, kind) == (20, 24, 1)
    assert gvff == ROWS['icon_last_table']['address'] + 0x18                  # the GVFF after the stock table
    assert struct.unpack_from('<HHII', data, symbols['a_icon'] - base) == (36, 36, 1, symbols['a_gvff'])
    assert struct.unpack_from('<2I', data, symbols['icon_words'] - base) == (0xff000e85, 0xff000e86)

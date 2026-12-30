"""Noise reduction below -4 on the X-T4 2.12 (../noise_floor.c): source and firmware checks, no
mod build and no firmware execution.

- The target links lib/menu-stock-choices/noise-xt3 (which selects its xt4-212 binding for this body) and
  lib/custom-setting-extras for the X-T4.
- It hooks the first instruction of nr_luma_build and nr_chroma_build, each a located X-T4 symbol
  whose first word is a push.
- The X-T4 binding repoints the I.Q., MY MENU and Q NOISE REDUCTION tables' rows and records at
  its own copies, and has no custom-setting editor picker to repoint (the X-T3's C-SAVE list).
- lib/custom-setting-extras hooks the located save, recall, edit-load and profile copy.
- The firmware facts the hooks rely on: develop_block_build calls each builder once, at the
  return addresses the mod compares, with the luma block at out + 2 and the chroma block at
  out + 0x1192 (the X-T3's is at out + 0x118e; the hook receives it as an argument)."""
import json
from pathlib import Path
import re
import struct
import sys

import pytest
from tools import firmware_registry, stock_facts

HERE = Path(__file__).resolve().parent
MODS = HERE.parents[4]
ROOT = MODS.parents[1]
FIRMWARE = 'xt4-212'
ROWS = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'facts.json').read_text())['facts']['mod_symbols']['value']['symbols']
SYMBOLS = {name: row['address'] for name, row in ROWS.items()}
# The function both return sites lie in, with its committed bounds.
DEVELOP = SYMBOLS['develop_block_build']
DEVELOP_END = 0x0207fef8
SOURCE = (HERE.parent / 'noise_floor.c').read_text()
BINDING = (MODS / 'lib/menu-stock-choices/noise-xt3/xp4/noise.c').read_text()
PROVIDER = MODS / 'lib/custom-slots/xp4/copy-slot'
GATES = (PROVIDER / 'arch/arm32/hooks.S').read_text()


@pytest.fixture(scope='module')
def stock_image():
    from decomp.mods.lib.films.xt3 import curve_registry
    try:
        return curve_registry.firmware_reader(FIRMWARE)
    except Exception as error:      # firmware not materialized
        pytest.skip(str(error))


def _word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def _bl_target(site, word):
    assert word >> 24 == 0xeb, hex(word)
    offset = (word & 0xffffff) << 2
    offset -= (offset & 0x2000000) << 1
    return site + 8 + offset


def _entry_hooks(text):
    return dict(re.findall(r'^FM_HOOK_ENTRY_ARGS\((\w+),\s*(\w+)\);', text, re.M))


def test_the_x_t4_target_links_the_binding_and_the_extras():
    target = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
    libs = json.loads((MODS / 'targets/wiring' / f"{target['library_wiring']}.json").read_text())['libs']
    assert 'menu-stock-choices/noise-xt3' in libs['development/xp4/noise-floor']
    selection = json.loads((MODS / 'lib/menu-stock-choices/noise-xt3/lib.json').read_text())['xp4_targets'][FIRMWARE]
    assert selection == {'sources': ['xp4/noise.c', 'rows.c'], 'include': 'include/xt4-212'}
    noise = json.loads((MODS / 'lib/menu-stock-choices/noise-xt3/lib.json').read_text())
    assert 'custom-setting-extras' in noise['xp4']['libs']


def test_the_mod_hooks_both_builders_at_located_pushes(stock_image):
    hooks = _entry_hooks(SOURCE)
    assert hooks == {'nr_luma_build': 'nr_xp4_luma_build', 'nr_chroma_build': 'nr_xp4_chroma_build'}
    for symbol in hooks:
        assert _word(stock_image, SYMBOLS[symbol]) >> 16 == 0xe92d, symbol     # stmfd sp!, {...}


def test_the_binding_repoints_the_noise_reduction_tables():
    words = re.findall(r'^FM_HOOK_WORD\(\(unsigned int\)(\w+) \+ XPP_MENU_(ROWS|RESOURCES)_OFFSET, (\w+), (\w+),',
                       BINDING, re.M)
    assert sorted((table, field, new) for table, field, new, _ in words) == [
        ('quickmenu_nr_table', 'RESOURCES', 'xpp_stock_noise_quick_records'),
        ('quickmenu_nr_table', 'ROWS', 'xpp_stock_noise_quick_rows'),
        ('recmenu_nr_alt_table', 'RESOURCES', 'xpp_stock_noise_menu_records'),
        ('recmenu_nr_alt_table', 'ROWS', 'xpp_stock_noise_menu_rows'),
        ('recmenu_nr_table', 'RESOURCES', 'xpp_stock_noise_menu_records'),
        ('recmenu_nr_table', 'ROWS', 'xpp_stock_noise_menu_rows'),
    ]
    for table in ('recmenu_nr_table', 'recmenu_nr_alt_table', 'quickmenu_nr_table'):
        assert table in SYMBOLS, table
    assert 'csave' not in BINDING.lower()


def _gates(text):
    """{symbol: expected first word} of the provider's bank_gate lines."""
    return {symbol: int(word, 16) for symbol, word in re.findall(
        r'^bank_gate (\w+), \w+, (0x[0-9a-f]+)', text, re.M)}


def test_the_custom_setting_operations_are_hooked_by_the_x_t4_provider(stock_image):
    gates = _gates(GATES)
    assert set(gates) == {'custom_setting_save', 'custom_setting_save_alt', 'custom_setting_recall',
                          'custom_setting_edit_load'}
    # The copy's entry word differs by body, so the provider takes it from the target's
    # custom_profile_copy_entry field rather than a bank_gate line.
    assert re.search(r'^fm_hook_insn custom_profile_copy, FM_CustomSlotsXp4CopyGate, '
                     r'CUSTOM_SLOTS_XP4_COPY_SLOT_CUSTOM_PROFILE_COPY_ENTRY, FM_PHASE_MAIN$', GATES, re.M)
    target = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
    gates['custom_profile_copy'] = int(target['custom_profile_copy_entry'], 16)
    for symbol, word in gates.items():
        assert symbol in SYMBOLS, symbol
        assert _word(stock_image, SYMBOLS[symbol]) == word, symbol    # the entry word the hook replays
    manifest = json.loads((PROVIDER / 'lib.json').read_text())
    assert manifest['stock_package'] == 'target'


def test_the_menu_save_entry_is_a_second_entry_of_the_save_shape():
    assert SYMBOLS['custom_setting_save_alt'] == 0x02044454
    assert ROWS['custom_setting_save_alt']['variant'] is True
    assert ROWS['custom_setting_save_alt']['reference_name'] == 'custom_setting_save'
    target = json.loads((MODS / f'targets/{FIRMWARE}.json').read_text())
    wiring = json.loads((MODS / 'targets/wiring' / f"{target['library_wiring']}.json").read_text())
    extras = wiring['libs']['custom-setting-extras']
    assert 'custom-slots' in extras
    assert not any(lib.startswith('custom-slots/') for lib in extras)
    providers = [lib for lib in wiring['libs']['custom-slots'] if lib.startswith('custom-slots/')]
    assert providers == ['custom-slots/xp4/copy-slot']


def test_develop_block_build_calls_each_builder_once(stock_image):
    for builder, returned, block in (('nr_luma_build', 'develop_nr_luma_return', (0xe2851002,)),
                                     ('nr_chroma_build', 'develop_nr_chroma_return', (0xe2851d46, 0xe2811012))):
        site = SYMBOLS[returned] - 4
        assert DEVELOP < site < DEVELOP_END
        assert _bl_target(site, _word(stock_image, site)) == SYMBOLS[builder]
        calls = [a for a in range(DEVELOP, DEVELOP_END, 4)
                 if _word(stock_image, a) >> 24 == 0xeb and _bl_target(a, _word(stock_image, a)) == SYMBOLS[builder]]
        assert calls == [site], builder
        # add r1, r5, #2 (luma); add r1, r5, #0x1180; add r1, r1, #0x12 (chroma); then mov r0, r4
        setup = [_word(stock_image, site - 4 * (len(block) + 1) + 4 * i) for i in range(len(block))]
        assert setup == list(block), builder
        assert _word(stock_image, site - 4) == 0xe1a00004, builder

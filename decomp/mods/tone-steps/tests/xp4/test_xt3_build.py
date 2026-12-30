"""tone-steps on the X-T3 5.11 (../../xp4/tone_steps.c): build-level checks, no firmware execution.

- The card hooks the first instruction of highlight_shadow_curve_merge and repoints the HIGHLIGHT
  TONE and SHADOW TONE tables' rows and records (I.Q., MY MENU, Q and the custom-setting editor) at
  the binding's copies; the audit names only the stock-choice library's declared bank writers.
- The firmware facts the hook relies on: highlight_shadow_curve_build calls the merge once, at the
  return address the mod compares, with profile +0x54 (SHADOW) in r1 and +0x53 (HIGHLIGHT) in r2;
  the only other call is the scene/filter variant's; the merge writes 40 points."""
import json
from pathlib import Path
import struct
import sys

import pytest

MODS = Path(__file__).resolve().parents[3]
MOD = MODS / 'tone-steps'
FIRMWARE = 'xt3-511'
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in TARGET['symbols'].items()}


def _available():
    from decomp.tools import mod_sd_card_a7
    from tools import firmware_registry as registry
    try:
        entry = registry.load(FIRMWARE)
        registry.source_path(entry)
        build_cpu, build_toolchain, _ = mod_sd_card_a7.toolchain_modules()
        cpu = build_cpu.for_firmware(entry)
        tools = build_toolchain.resolve(cpu.toolchain, registry.ROOT, None)
        build_toolchain.verify_host_tools(cpu.toolchain, registry.ROOT, tools.root)
    except (OSError, KeyError, ValueError) as error:
        return str(error)
    return None


@pytest.fixture(scope='module')
def built():
    reason = _available()
    if reason is not None:
        pytest.skip(reason)
    from decomp.tools import mod_ninja_xpp
    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request((str(MOD),), target=FIRMWARE))
    return generation, json.loads((generation / 'manifest.json').read_text())


@pytest.fixture(scope='module')
def read():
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


def _calls(read, target, start, end):
    return [a for a in range(start, end, 4)
            if _word(read, a) >> 24 == 0xeb and _bl_target(a, _word(read, a)) == target]


def test_the_card_hooks_the_merge(built):
    _, manifest = built
    words = [w for w in manifest['words'] if w.get('symbol') == 'highlight_shadow_curve_merge']
    assert len(words) == 1
    assert int(words[0]['address'], 16) == SYMBOLS['highlight_shadow_curve_merge']
    assert int(words[0]['old'], 16) == 0xe92d48f0
    assert words[0]['name'] == 'tone_xt3_merge_hook_entry'


def test_the_card_repoints_the_tone_tables(built):
    _, manifest = built
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    planned = {int(w['address'], 16): int(w['new'], 16) for w in manifest['words']}
    rows, records = (int(f['offset']) for f in TARGET['menu_layout']['table_header']['fields']
                     if f['name'] in ('rows', 'resources'))
    for axis in ('highlight', 'shadow'):
        for table, stem in ((f'recmenu_{axis}_table', 'menu'), (f'recmenu_{axis}_alt_table', 'menu'),
                            (f'quickmenu_{axis}_table', 'quick'), (f'csave_{axis}_table', 'csave')):
            assert planned[SYMBOLS[table] + rows] == symbols[f'xpp_stock_{axis}_{stem}_rows'], table
            assert planned[SYMBOLS[table] + records] == symbols[f'xpp_stock_{axis}_{stem}_records'], table


def test_the_audit_names_only_the_declared_bank_writers(built):
    _, manifest = built
    audit, = [m for m in manifest['audit']['mods'] if m['name'] == 'tone-steps']
    assert audit['exceptions'] == []
    assert sorted(w['name'] for w in audit['persistent_writes']) == ['settings_bank0', 'settings_bank_slots']
    for call in audit['writer_calls']:
        assert call['undeclared'] == [], call


def test_the_build_calls_the_merge_once_on_its_normal_path(read):
    build, merge = SYMBOLS['highlight_shadow_curve_build'], SYMBOLS['highlight_shadow_curve_merge']
    site = SYMBOLS['hs_build_merge_return'] - 4
    assert _calls(read, merge, build, build + 0x208) == [site]
    # r1 = profile+0x54 (SHADOW), r2 = profile+0x53 (HIGHLIGHT) just before the call (r5 = profile).
    window = [_word(read, a) for a in range(site - 0x14, site)]
    assert 0xe5d52053 in window and 0xe5d51054 in window        # ldrb r2,[r5,#0x53]; ldrb r1,[r5,#0x54]


def test_the_merge_has_two_callers_and_writes_forty_points(read):
    merge = SYMBOLS['highlight_shadow_curve_merge']
    # The two calls next to it; a scan of both executable streams for bl/b to the merge found no
    # other (xp4/README.md).
    callers = _calls(read, merge, merge - 0x1000, merge + 0x1000)
    assert callers == [0x1d748bc, SYMBOLS['hs_build_merge_return'] - 4]
    assert _word(read, merge) == 0xe92d48f0
    body = [_word(read, a) for a in range(merge, merge + 0xcc, 4)]
    assert body.count(0xe3540027) == 2                          # cmp r4, #39: the 40-point copies

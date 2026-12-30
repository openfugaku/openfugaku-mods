"""tone-curve on the X-T3 5.11 (../../xp4/tone_curve.c): build-level checks, no firmware execution.

- The card links the port's stock-row rule (`.xpp.menu_rows`) and its TONE CURVE item, and gives the
  port's start() the `.xpp.late_start` entry that lib/xpp-settings runs from its hook on
  ui_display_off_policy.
- The audit names only the declared bank writes.
- The target header's values match the image: RECMENU_IMAGE_TBL's rows for recmenu_highlight_table
  and recmenu_shadow_table carry keys XPP_TONE_CURVE_ROW_HIGHLIGHT / _SHADOW, and those tables
  carry properties XPP_SETP_HIGHLIGHT / XPP_SETP_SHADOW."""
import json
from pathlib import Path
import re
import struct
import sys

import pytest

MODS = Path(__file__).resolve().parents[3]
MOD = MODS / 'tone-curve'
FIRMWARE = 'xt3-511'
TARGET = json.loads((MODS / 'targets' / f'{FIRMWARE}.json').read_text())
SYMBOLS = {name: int(value, 16) for name, value in TARGET['symbols'].items()}
HEADER = {name: int(value, 0) for name, value in re.findall(
    r'^#define (XPP_SETP_(?:HIGHLIGHT|SHADOW)|XPP_TONE_CURVE_ROW_(?:HIGHLIGHT|SHADOW)) (0x[0-9a-f]+)$',
    (MODS / 'targets' / f'{FIRMWARE}.h').read_text(), re.M)}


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


def _elf_symbols(path, field='st_value'):
    from elftools.elf.elffile import ELFFile
    with path.open('rb') as stream:
        table = ELFFile(stream).get_section_by_name('.symtab')
        return {symbol.name: symbol[field] for symbol in table.iter_symbols() if symbol.name}


def _word(read, address):
    return struct.unpack('<I', read(address, 4))[0]


def test_the_header_names_both_rows_and_properties():
    assert sorted(HEADER) == ['XPP_SETP_HIGHLIGHT', 'XPP_SETP_SHADOW',
                              'XPP_TONE_CURVE_ROW_HIGHLIGHT', 'XPP_TONE_CURVE_ROW_SHADOW']


def test_the_card_links_the_row_rule_and_the_item(built):
    generation, manifest = built
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    assert 'tone_curve_item' in symbols
    # One rule (struct xpp_menu_row_rule), the only one in this selection.
    rule = _elf_symbols(generation / 'mods.elf', 'st_size')['tone_curve_rows']
    assert rule > 0
    assert symbols['tone_curve_rows'] == symbols['__xpp_menu_rows_start']
    assert symbols['__xpp_menu_rows_end'] - symbols['__xpp_menu_rows_start'] == rule


def test_start_runs_from_the_late_start_list(built):
    generation, manifest = built
    elf = _elf_symbols(generation / 'mods.elf')
    entry, start = elf['x70_init_late_entry_start'], elf['start']
    assert elf['__xpp_late_start_start'] <= entry < elf['__xpp_late_start_end']
    image = (generation / 'region.bin').read_bytes()
    region, = [r for r in manifest['regions'] if r['file'] == 'region.bin']
    offset = entry - int(region['address'], 16)
    assert struct.unpack('<I', image[offset:offset + 4])[0] == start
    hook, = [w for w in manifest['words'] if w.get('symbol') == 'ui_display_off_policy']
    assert int(hook['address'], 16) == SYMBOLS['ui_display_off_policy']
    assert hook['name'] == 'xpp_settings_late_start_entry'


def test_the_audit_names_only_the_declared_bank_writes(built):
    _, manifest = built
    audit, = [m for m in manifest['audit']['mods'] if m['name'] == 'tone-curve']
    assert audit['exceptions'] == []
    assert sorted(w['name'] for w in audit['persistent_writes']) == ['settings_bank0', 'settings_bank_slots']
    for call in audit['writer_calls']:
        assert call['undeclared'] == [], call


def test_the_iq_rows_and_properties_match_the_header(read):
    end = int(TARGET['menu_layout']['row_end'], 16)
    rows, at = {}, SYMBOLS['recmenu_image_rows']
    while (key := _word(read, at)) != end and len(rows) < 64:
        rows[_word(read, at + 4)] = key
        at += 8
    for axis in ('HIGHLIGHT', 'SHADOW'):
        table = SYMBOLS[f'recmenu_{axis.lower()}_table']
        assert rows[table] == HEADER[f'XPP_TONE_CURVE_ROW_{axis}'], axis
        assert struct.unpack('<H', read(table + 4, 2))[0] == HEADER[f'XPP_SETP_{axis}'], axis

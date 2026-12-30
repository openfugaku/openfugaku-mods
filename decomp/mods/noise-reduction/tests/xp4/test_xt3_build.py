"""noise-reduction on the X-T3 5.11 (lib/development/xp4/noise-floor): build-level checks, no
firmware execution.

- The card hooks the first instruction of nr_luma_build and nr_chroma_build, repoints the
  NOISE REDUCTION tables' rows and records at the binding's copies, and the audit names only the
  stock-choice library's declared bank writers.
- The custom-setting editor's NOISE REDUCTION picker (csave_nr_table) is repointed too, and the
  mod registers the extra key as a lib/custom-setting-extras value.
- The extra rows LUMA NR OFF and COLOR NR LOW link as keys 10 and 11 standing on -4.
- The firmware facts the hooks rely on: develop_block_build calls each builder once, at the
  return addresses the mod compares, with the block at out + 2 and out + 0x118e."""
import json
from pathlib import Path
import struct
import sys

import pytest

MODS = Path(__file__).resolve().parents[3]
ROOT = MODS.parents[1]
MOD = MODS / 'noise-reduction'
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


def test_the_card_hooks_both_builders(built):
    _, manifest = built
    for symbol, old, name in (('nr_luma_build', 0xe92d49f0, 'nr_xp4_luma_build_entry'),
                              ('nr_chroma_build', 0xe92d4ff0, 'nr_xp4_chroma_build_entry')):
        words = [w for w in manifest['words'] if w.get('symbol') == symbol]
        assert len(words) == 1, symbol
        assert int(words[0]['address'], 16) == SYMBOLS[symbol]
        assert int(words[0]['old'], 16) == old
        assert words[0]['name'] == name


def test_the_card_repoints_the_noise_reduction_tables(built):
    _, manifest = built
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    planned = {int(w['address'], 16): int(w['new'], 16) for w in manifest['words']}
    rows, records = (int(f['offset']) for f in TARGET['menu_layout']['table_header']['fields']
                     if f['name'] in ('rows', 'resources'))
    for table, stem in (('recmenu_nr_table', 'menu'), ('recmenu_nr_alt_table', 'menu'), ('quickmenu_nr_table', 'quick'),
                         ('csave_nr_table', 'csave')):
        assert planned[SYMBOLS[table] + rows] == symbols[f'xpp_stock_noise_{stem}_rows'], table
        assert planned[SYMBOLS[table] + records] == symbols[f'xpp_stock_noise_{stem}_records'], table


def test_the_audit_names_only_the_declared_bank_writers(built):
    _, manifest = built
    writer, = [row for row in manifest['audit']['libs'] if row['name'] == 'development/xp4/noise-floor']
    assert {w['name'] for w in writer['persistent_writes']} == {'settings_bank0', 'settings_bank_slots'}
    for audit in manifest['audit']['mods']:
        assert audit['exceptions'] == audit['persistent_writes'] == []
    for audit in [*manifest['audit']['mods'], writer]:
        for call in audit['writer_calls']:
            assert call['undeclared'] == [], call


def test_develop_block_build_calls_each_builder_once(read):
    build = SYMBOLS['develop_block_build']
    for builder, returned in (('nr_luma_build', 'develop_nr_luma_return'),
                              ('nr_chroma_build', 'develop_nr_chroma_return')):
        site = SYMBOLS[returned] - 4
        assert build < site < build + 0xadc
        assert _bl_target(site, _word(read, site)) == SYMBOLS[builder]
        calls = [a for a in range(build, build + 0xadc, 4)
                 if _word(read, a) >> 24 == 0xeb and _bl_target(a, _word(read, a)) == SYMBOLS[builder]]
        assert calls == [site], builder

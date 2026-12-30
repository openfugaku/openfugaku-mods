"""jpeg-max on the X-T20 2.11 (lib/encoder/xpp/ultrafine): build-level checks, no firmware
execution.

- The card hooks metadata_prepare_tables' first instruction, and the audit names only the
  stock-choice library's declared bank writer.
- The firmware facts the hook relies on: metadata_submit_compression is the only caller and
  passes request + 0xa0 after storing the attempt's scale in history[index].value; the
  prepare routine returns unless channel+0x29 == 1; the scaler computes
  clamp((scale * option * base[order[i]]) >> 10, 1, 255), and every coefficient of the three
  base tables is small enough that scale 16 with option 1 gives 1.
"""
import json
import struct
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry
from tools.code_shape import digest

MODS = Path(__file__).resolve().parents[3]
ASPECT_TESTS = MODS / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import FIRMWARE, available  # noqa: E402

MOD = MODS / 'jpeg-max'
TARGET = registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json'
PREPARE_ENTRY = 0xe92d4bf0                  # push {r4-r8, sb, fp, lr}
SUBMIT = 0x292b36c                          # metadata_submit_compression
BASE_TABLES = (0x190018c, 0x19001cc, 0x190014c)   # primary, secondary, alternate secondary
SCALER = 0x15478c8                          # jpeg_scale_quantization_table
ALL_ONES_SCALE = 16

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')


def _target():
    return {k: int(v, 16) for k, v in json.loads(TARGET.read_text())['symbols'].items()}


def _base():
    from tools.sd_boot import xpp_mods
    try:
        base, _, _ = xpp_mods.base_image(FIRMWARE)
    except (OSError, KeyError) as error:
        pytest.skip(str(error))
    return base.data


def _words(base, address, count):
    return struct.unpack_from(f'<{count}I', base, address)


def _bl_target(site, word):
    offset = (word & 0xffffff) << 2
    offset -= (offset & 0x2000000) << 1
    return site + 8 + offset


@pytest.fixture(scope='module')
def built():
    from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (MOD,), region='located-0', mode='image', nonce=None, target=FIRMWARE,
        layout_strict=True, library_root=mod_sd_card_a7.LIBS))
    return json.loads((generation / 'manifest.json').read_text())


def test_the_card_hooks_metadata_prepare_tables(built):
    prepare = _target()['metadata_prepare_tables']
    words = [w for w in built['words'] if w.get('symbol') == 'metadata_prepare_tables']
    assert len(words) == 1
    assert int(words[0]['address'], 16) == prepare
    assert int(words[0]['old'], 16) == PREPARE_ENTRY
    assert words[0]['name'] == 'jpeg_max_prepare_tables_entry'


def test_the_audit_names_only_the_declared_bank_writer(built):
    owners = [*built['audit']['mods'], *built['audit']['libs']]
    named = {w['name'] for owner in owners for w in owner['persistent_writes']}
    # The X-T20 stock save also refreshes the bank mirror, canonical block and custom journal.
    assert named == {
        'canonical_block', 'canonical_custom_slots', 'custom_journal_buffers', 'settings_bank0',
        'settings_bank0_mirror', 'settings_bank_slots'}
    assert all(audit['exceptions'] == [] for audit in built['audit']['mods'])
    for audit in owners:
        for call in audit['writer_calls']:
            assert call['undeclared'] == [], call


def test_submit_is_the_only_caller_and_passes_the_channel():
    base, prepare = _base(), _target()['metadata_prepare_tables']
    import numpy
    code = numpy.frombuffer(base, dtype='<u4', count=len(base) // 4)
    sites = numpy.nonzero((code >> 24) == 0xeb)[0] * 4
    callers = [int(s) for s in sites if _bl_target(int(s), int(code[s // 4])) == prepare]
    assert callers == [0x292b3c0]
    # The caller records the scale, then passes the channel, option and alternate.
    assert digest(_words(base, 0x292b3a4, 8)) == '75533f695cd874395dbd5acb5212cd7287ed12e6cd6017a259721c4e0edbac52'
    assert prepare == 0x292b2e8 and 0x292b3c0 < SUBMIT + 0x80


def test_prepare_returns_unless_the_channel_is_enabled():
    base = _base()
    assert _words(base, 0x292b2f8, 3) == (0xe5d0c029, 0xe35c0001, 0x18bd8bf0)   # ldrb [r0,#0x29]; cmp #1; popne


def test_scale_16_with_option_1_gives_all_ones_tables():
    base = _base()
    assert _words(base, SCALER + 0x10, 1) == (0xe0030392,)          # mul r3, r2, r3: scale * option
    assert _words(base, SCALER + 0x34, 2) == (0xe00c0593, 0xe1a0c52c)   # mul ip, r3, r5; lsr ip, #10
    assert _words(base, SCALER + 0x48, 2) == (0xe35c0000, 0x03a0c001)   # cmp #0; moveq #1
    for table in BASE_TABLES:
        coefficients = base[table:table + 64]
        assert max(ALL_ONES_SCALE * 1 * c >> 10 for c in coefficients) <= 1, hex(table)


def test_allocation_hooks_replace_only_the_reviewed_main_size_calls(built):
    target = _target()
    for name, site, callee in (
        ('jpeg_output_allocation', 'jpeg_background_output_size_site', 'record_background_operation_memory_size'),
        ('jpeg_current_output_allocation', 'jpeg_current_output_size_site', 'conversion_lookup_buffer_size'),
    ):
        hook, = [w for w in built['words'] if w.get('name') == name]
        address = int(hook['address'], 16)
        assert address == target[site]
        assert _bl_target(address, int(hook['old'], 16)) == target[callee]
        assert _bl_target(address, int(hook['new'], 16)) == int(built['symbols'][name], 16)
    # The second current-frame size call is the stock mode-10 preview.
    assert 0x1645ff8 not in [int(w['address'], 16) for w in built['words']]


def test_shared_menu_and_quality_readers_are_inherited_from_their_libraries(built):
    audits=built['audit']['mods']
    pairs={(row['data'],row['reader']) for audit in audits for row in audit['stock_reads']}
    assert ('xpp_menu_entries_image_rows','menu_current_row_key_read') in pairs
    assert ('xpp_menu_entries_setup_root_rows','menu_table_boot_row_read') in pairs
    for surface in ('menu','fn','quick'):
        rows=f'xpp_stock_quality_{surface}_rows'
        assert (rows,'menu_table_boot_row_read') in pairs
        assert (rows,'menu_value_resource_read_2') in pairs
        assert (rows,'menu_value_resource_read_4') in pairs
        assert (rows,'menu_row_availability_read_2') in pairs
        assert (f'xpp_stock_quality_{surface}_records','menu_value_resource_read_3') in pairs
    for audit in audits:
        # One named reader can stand for several load instructions, and a strided read (offsets,
        # stride) expands into one row per word: each still enters the audit once.
        reads=[(row['data_start'],row['data_end'],row['reader_address']) for row in audit['stock_reads']]
        assert len(set(reads))==len(reads)
    # Reader declarations do not turn into mode exceptions or extra write ranges.
    assert all(audit['exceptions']==[] for audit in audits)
    assert all(audit['persistent_writes']==[] for audit in audits)

"""FILM EFFECTS on the X-T20 2.11: build-level checks, no firmware execution.

- The card hooks the still JPEG request's begin-handler slot once, through the target symbol
  `xpp_still_begin_slot`.
- The nine still passes link in registry order with the flags their
  algorithms need (canonical plane order; the arena for HALATION and LIGHT LEAKS; the stamp in a
  burst).
- The shared XPP declarations keep main's menu engine and row rules.
- No mod source spells a firmware address. All ten mods declare the four UI modes. Only the
  seven mods with bank snapshots declare the two settings ranges.
- The effect arena holds HALATION, CLARITY and LIGHT LEAKS on a 6000 x 4000 plane.
- The continuous-drive byte remains unlocated; no drive switch is defined.
"""
import json
import re
import struct
from pathlib import Path

import pytest

from decomp.tools import mod_elf
from tools.code_shape import digest
from tools import firmware_registry as registry

MODS = Path(__file__).resolve().parents[3]
ASPECT_TESTS = MODS / 'aspect-ratio' / 'xpp' / 'tests'
if str(ASPECT_TESTS) not in __import__('sys').path:
    __import__('sys').path.insert(0, str(ASPECT_TESTS))

from decomp.mods.lib.menu.xpp.tests.xt20_camera import FIRMWARE, available  # noqa: E402

SPECS = ['clarity', 'color-chrome', 'halation', 'light-leaks', 'film-borders', 'date-stamp', 'tone-effects',
         'effects-shuffle', 'monochromatic-color']
ADDRESSES = ('xpp_still_begin_slot', 'metadata_begin_compression', 'ui_mode', 'xpp_l1_table_ptr', 'tx_current_threads',
             'xpp_native_heap_allocate', 'xpp_native_heap_release', 'recmenu_image_table', 'calendar_read',
             'setp_effective_get', 'setp_conv_tables')

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')


def _target():
    return {k: int(v, 16) for k, v in json.loads((registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json').read_text())['symbols'].items()}


def _base():
    from tools.sd_boot import xpp_mods
    try:
        base, _, _ = xpp_mods.base_image(FIRMWARE)
    except (OSError, KeyError) as error:
        pytest.skip(str(error))
    return base.data


def _build():
    from decomp.tools import mod_ninja_xpp, mod_sd_card_a7
    return mod_ninja_xpp.build(mod_ninja_xpp.Request(
        tuple(str(MODS / name) for name in SPECS), region='located-0', mode='image', nonce=None, target=FIRMWARE,
        layout_strict=True, library_root=mod_sd_card_a7.LIBS))


@pytest.fixture(scope='module')
def generation():
    return _build()


@pytest.fixture(scope='module')
def built(generation):
    return json.loads((generation / 'manifest.json').read_text())


@pytest.fixture(scope='module')
def regions(built, generation):
    out = {}
    for region in built['regions']:
        out[region['name']] = ((generation / region['file']).read_bytes(), int(region['address'], 16))
    return out


def read(regions, address, count):
    for data, base in regions.values():
        if base <= address < base + len(data):
            return data[address - base:address - base + count]
    raise AssertionError(f'{address:#x} is in no mod region')


def word(regions, address):
    return struct.unpack('<I', read(regions, address, 4))[0]


def cstring(regions, address):
    out = b''
    while True:
        chunk = read(regions, address + len(out), 16)
        if 0 in chunk:
            return (out + chunk[:chunk.index(0)]).decode()
        out += chunk


def symbol(built, name):
    assert name in built['symbols'], name
    return int(built['symbols'][name], 16)


def test_the_card_hooks_the_begin_handler_slot_once(built):
    slot = _target()['xpp_still_begin_slot']
    words = [w for w in built['words'] if w.get('symbol') == 'xpp_still_begin_slot']
    assert len(words) == 1
    assert int(words[0]['address'], 16) == slot == 0x292d47c
    assert int(words[0]['old'], 16) == _target()['metadata_begin_compression']
    assert not int(words[0]['new'], 16) & 3
    assert {m['name'] for m in built['mods']} >= set(SPECS)


def test_the_six_passes_link_in_order(generation, regions):
    # Enrollments are local to their owner. The manifest exports globals only.
    symbols = mod_elf.load_elf((generation / 'mods.elf').read_bytes()).get_section_by_name('.symtab')
    expected = {
        'color_chrome': (100, 0), 'tone_effects': (120, 0),
        'clarity': (220, 4), 'halation': (300, 4), 'mist': (350, 4),
        'light_leaks': (400, 4), 'film_borders': (500, 0), 'date_stamp': (900, 2),
    }
    for name, order_and_flags in expected.items():
        descriptor, = symbols.get_symbol_by_name(f'{name}_still_pass')
        assert struct.unpack('<2I', read(regions, descriptor['st_value'], 8)) == order_and_flags, name
    registry = (MODS / 'lib/still-passes/xpp/registry.h').read_text()
    positions = [registry.index('XPP_STILL_PASS_' + key) for key in
                 ('COLOR', 'TONE', 'TEXTURE', 'LOCAL_CONTRAST', 'LIGHT', 'DIFFUSION', 'LEAK', 'BORDER', 'STAMP')]
    assert positions == sorted(positions)


def check_shared_settings_sections_link_once(built, regions):
    start = symbol(built, '__xpp_settings_files_start')
    end = symbol(built, '__xpp_settings_files_end')
    owners = [word(regions, addr) for addr in range(start, end, 4)]
    for name in ('color_chrome', 'light_leaks', 'halation', 'mist', 'date_stamp'):
        owner = symbol(built, f'{name}_settings')
        assert owners.count(owner) == 1
        assert cstring(regions, word(regions, owner)) == name.replace('_', '-')


def test_every_mod_declares_the_menu_modes_and_bank_snapshot_ranges(built, regions):
    check_shared_settings_sections_link_once(built, regions)
    for name in SPECS:
        audit, = [m for m in built['audit']['mods'] if m['name'] == name]
        assert audit['modes'] == ['REC', 'PLAY', 'SETUP_REC', 'SETUP_PLAY'], name
        assert audit['exceptions'] == [], name
        if name in ('clarity', 'tone-effects', 'monochromatic-color'):
            assert audit['persistent_writes'] == [], name
            assert audit['writer_calls'] == [], name
        else:
            names = sorted(w['name'] if isinstance(w, dict) else w for w in audit['persistent_writes'])
            assert names == ['settings_bank0', 'settings_bank_slots'], name
            assert {call['name'] for call in audit['writer_calls']} <= {'bank_snapshot'}, name


def test_the_arena_and_unlocated_drive_switch(built, regions):
    assert word(regions, symbol(built, 'xpp_still_arena_bytes')) == 338688
    header = (registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.h').read_text()
    assert not re.search(r'^#define XPP_STILL_DRIVE_CONTINUOUS', header, re.M)
    assert _target()['malloc'] == 0xde3b4c and _target()['free'] == 0xde3b6c   # aliases of the wrappers below
    assert _target()['xpp_native_heap_allocate'] == 0xde3b4c
    assert _target()['xpp_native_heap_release'] == 0xde3b6c


def test_primary_square_sizes_match_the_xt20_image_size_tables():
    base = _base()
    widths = struct.unpack_from('<12I', base, 0xf616d0)
    heights = struct.unpack_from('<12I', base, 0xf61ffc)
    # Each row is one size (L, M, S), with native aspect 1:1 in its fourth column.
    assert widths[3::4] == heights[3::4] == (4000, 2832, 2000)
    header = (registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.h').read_text()
    assert re.search(r'^#define XPP_STILL_SQUARE_SIZES 2832u, 2000u$', header, re.M)


def test_no_mod_source_spells_a_firmware_address():
    addresses = {_target()[name] for name in ADDRESSES}
    patterns = [re.compile(r'(?<![0-9a-fA-F])0x0?%x\b' % address) for address in addresses]
    patterns += [re.compile(r'(?<![0-9a-fA-F])0?%x\b' % address) for address in addresses]
    comment = re.compile(r'/\*.*?\*/|//[^\n]*', re.S)
    sources = []
    for name in ('date-stamp', 'tone-effects', 'effects-shuffle'):
        sources += list((MODS / name / 'xpp').glob('*.c')) + list((MODS / name / 'xpp').glob('*.h'))
    for name in ('light-leaks', 'halation', 'color-chrome', 'film-borders', 'date-stamp'):
        sources += list((MODS / name).glob('*.c')) + list((MODS / name).glob('*.h'))
    for name in ('halation', 'light-leaks', 'film-border'):
        sources += list((MODS / 'lib' / name / 'xpp').rglob('*.c'))
        sources += list((MODS / 'lib' / name / 'xpp').rglob('*.S'))
    sources += list((MODS / 'lib/light-leaks/xpp/include').glob('*.h'))
    sources += list((MODS / 'lib/film-border').glob('*.h'))
    for source in sources:
        text = comment.sub('', source.read_text())
        for pattern in patterns:
            assert not pattern.search(text), f'{source}: firmware address {pattern.pattern}'


def test_the_sections_use_shared_settings_codecs():
    for name, stem, section in (
        ('color-chrome', 'color_chrome', '"color-chrome"'),
        ('date-stamp', 'date_stamp', '"date-stamp"'),
        ('film-borders', 'borders', 'BORDERS_SECTION'),
    ):
        directory = MODS / name
        assert '#include "settings.h"' in (directory / f'{stem}.c').read_text()
        assert f'FM_NATIVE_SETTINGS_SECTION({stem}_settings, WHEN_READY, {section},' in (directory / 'settings.h').read_text()

    assert '#include "../settings.h"' in (MODS / 'date-stamp/xpp/date_stamp.c').read_text()
    assert '#define BORDERS_SECTION "film-borders"' in (MODS / 'film-borders/settings.h').read_text()
    settings = (MODS / 'lib/settings/include/x70_settings.h').read_text()
    assert 'X70_SETTINGS_SECTION(path, __VA_ARGS__)' in settings
    assert 'FM_NATIVE_SETTINGS_WHEN_READY(file, path) XPP_SETTINGS_FILE(file)' in settings


def test_native_task_imports_match_verified_instruction_words():
    base = _base()
    timer = _target()['dispatch_elapsed_milliseconds']
    assert digest(struct.unpack_from('<13I', base, timer)) == 'a38b35bf19a7e54b7c73cda0f8df45599bfe64d1c6f8137b989983badab518f1'
    for name, expected in (
        ('xpp_native_heap_allocate', '2bb5297143534cc7153fd27fa7404a4af2fe8a100e1b2c1da289c86715f255d4'),
        ('xpp_native_heap_release', '36be40fe5976a485f9351f5ffd8039419aeeab38087fbd55f629dcc2c5084412'),
    ):
        assert digest(struct.unpack_from('<8I', base, _target()[name])) == expected


def test_xt20_grain_property_and_menu_identity():
    base, target = _base(), _target()
    grain = target['recmenu_grain_table']
    assert struct.unpack_from('<2H', base, grain) == (0x2e, 0x2a)
    rows = target['recmenu_image_rows']
    assert struct.unpack_from('<2I', base, rows + 4 * 8) == (0xc9, grain)
    conversions = target['setp_conv_tables']
    assert struct.unpack_from('<I', base, conversions + 4 * 0x220)[0] == 0xe6bb84
    assert struct.unpack_from('<I', base, conversions + 4 * 0x355)[0] == 0xe6d6a4
    assert struct.unpack_from('<I', base, conversions + 4 * 0x35a)[0] == 0


def test_tone_target_reads_and_heap_size():
    base, target = _base(), _target()
    assert digest(struct.unpack_from('<5I', base, 0xbe7b28)) == 'ba4fbb1651c8a2a57c8c640fe128353842b5b7d6d976fc88c3a21548b7f74959'
    assert digest(struct.unpack_from('<5I', base, 0x23eab88)) == 'c805abd552f15f9f02ff14db75c01e0dad0d61b5025896479d1647f058e7f57e'
    assert target['osd_record_state'] == 0x109b214
    # Stored code -> menu key (the two middle columns vary by lookup direction).
    table = target['film_conv_table']
    rows = [struct.unpack_from('<4I', base, table + 16 * i) for i in range(20)]
    assert [rows[key][0] for key in range(8, 12)] == [7, 8, 9, 10]
    assert [rows[key][0] for key in range(16, 20)] == [14, 15, 16, 17]
    picker = struct.unpack_from('<I', base, target['recmenu_fsim_table'] + 0x10)[0]
    assert struct.unpack_from('<2I', base, picker + 6 * 8) == (15, target['recmenu_fsim_acros_table'])
    filters = struct.unpack_from('<I', base, target['recmenu_fsim_acros_table'] + 0x10)[0]
    assert struct.unpack_from('<2I', base, filters) == (16, 0)


def test_signed_tone_choices_keep_their_persisted_words(generation):
    menu = json.loads((generation / 'menu-manifest.json').read_text())
    items = {item['name']: item for item in menu['items']}
    assert [o['value'] for o in items['monochromatic_warm_cool_item']['options']] == [v & 0xffffffff for v in range(-9, 10)]
    assert [o['value'] for o in items['tone_balance_item']['options']] == [v & 0xffffffff for v in range(-2, 3)]

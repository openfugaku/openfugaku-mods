"""lib/menu-stock-choices on the X-T20 2.11 (../README.md): build-level checks (no firmware
execution) of each binding. The tests cover IMAGE QUALITY, FILM SIMULATION, NOISE REDUCTION
and the SCREEN SET-UP / MY MENU FRAMING GUIDELINE popup.

- The binding restates the stock rows of every IMAGE QUALITY list (the boot table walk may
  read them before library code runs); each must equal the firmware's, row for row, and end
  there. Card words repoint each header's rows and records at the binding's copies.
- The binding's label words are per-row words of the firmware's records: messages where it
  writes text, icon IDs where it writes an icon.
- Every seg5 table header of the binding's property is one of the binding's, or excluded
  with a reason.
- A mod that declares extra rows for a list whose binding is not on the card fails to link,
  and the builder names the binding.
- lib/menu alone links none of this library: its calls are weak.
- Every declared reader (a `*_shown_return` target symbol) is the return address of a BL to
  menu_shown_value.
"""
import json
import shutil
import struct
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

MODS = Path(__file__).resolve().parents[3]
ASPECT_TESTS = MODS / 'aspect-ratio' / 'xpp' / 'tests'

from decomp.mods.lib.menu.xpp.tests.xt20_camera import FIRMWARE, available  # noqa: E402

MOD = Path(__file__).resolve().parent / 'stock_test'
FILM_MOD = Path(__file__).resolve().parent / 'film_test'
NOISE_MOD = MODS / 'noise-reduction'      # its X-T20 object: -5 and -6 over -4
FRAMING_MOD = MODS / 'framing-guideline'
ENGINE_ONLY_MOD = MODS / 'lib' / 'menu' / 'xpp' / 'tests' / 'lists_test'
TARGET = registry.ROOT / 'decomp/mods/targets' / f'{FIRMWARE}.json'
ROW_END = 0x7ffffffe
QUALITY = 0x1ca
FILM = 0x1d4
NR = 0x1ae
FRAMING = 0xf1
ICON = (0xff000000, 0xff000fff)
# Per binding: its test mod, property, headers (header, stock rows, stock records, the
# binding's rows, the binding's records), per list (stock rows symbol) the stock row count
# and the label words as the binding declares them (text, second, icon, tile, badge), the
# test mod's like keys, and the property's headers left stock with the reason.
BINDINGS = {
    'image_quality': dict(
        mod=MOD, property=QUALITY,
        headers=[
            ('recmenu_quality_table', 'recmenu_quality_rows', 'recmenu_quality_resources',
             'xpp_stock_quality_menu_rows', 'xpp_stock_quality_menu_records'),
            ('recmenu_quality_alt_table', 'recmenu_quality_rows', 'recmenu_quality_resources',
             'xpp_stock_quality_menu_rows', 'xpp_stock_quality_menu_records'),
            ('fn_quality_table', 'fn_quality_rows', 'fn_quality_resources',
             'xpp_stock_quality_fn_rows', 'xpp_stock_quality_fn_records'),
            ('quickmenu_quality_table', 'quickmenu_quality_rows', 'quickmenu_quality_resources',
             'xpp_stock_quality_quick_rows', 'xpp_stock_quality_quick_records'),
        ],
        rows={'recmenu_quality_rows': 5, 'fn_quality_rows': 5, 'quickmenu_quality_rows': 5},
        roles={'recmenu_quality_rows': (1, 2, -1, -1, -1), 'fn_quality_rows': (2, -1, 4, -1, -1),
               'quickmenu_quality_rows': (-1, -1, -1, 4, -1)},
        likes=(0, 2),                  # FINE, FINE+RAW
        excluded={}),
    'film_simulation': dict(
        mod=FILM_MOD, property=FILM,
        headers=[
            ('recmenu_fsim_table', 'recmenu_fsim_rows', 'recmenu_fsim_resources',
             'xpp_stock_film_menu_rows', 'xpp_stock_film_menu_records'),
            ('recmenu_fsim_alt_table', 'recmenu_fsim_rows', 'recmenu_fsim_resources',
             'xpp_stock_film_menu_rows', 'xpp_stock_film_menu_records'),
            ('fn_fsim_table', 'fn_fsim_rows', 'fn_fsim_resources',
             'xpp_stock_film_fn_rows', 'xpp_stock_film_fn_records'),
            ('quickmenu_fsim_table', 'quickmenu_fsim_rows', 'quickmenu_fsim_resources',
             'xpp_stock_film_quick_rows', 'xpp_stock_film_quick_records'),
        ],
        rows={'recmenu_fsim_rows': 9, 'fn_fsim_rows': 9, 'quickmenu_fsim_rows': 15},
        roles={'recmenu_fsim_rows': (2, 3, 4, -1, 1), 'fn_fsim_rows': (2, 3, 4, -1, -1),
               'quickmenu_fsim_rows': (-1, -1, -1, 4, -1)},
        likes=(0,),                    # PROVIA
        excluded={'csave_fsim_table': 'custom-setting editor: no C1-C7 snapshots on this body'}),
    'noise_reduction': dict(
        mod=NOISE_MOD, property=NR,
        headers=[
            ('recmenu_nr_table', 'recmenu_nr_rows', 'recmenu_nr_resources',
             'xpp_stock_noise_menu_rows', 'xpp_stock_noise_menu_records'),
            ('recmenu_nr_alt_table', 'recmenu_nr_rows', 'recmenu_nr_resources',
             'xpp_stock_noise_menu_rows', 'xpp_stock_noise_menu_records'),
            ('quickmenu_nr_table', 'quickmenu_nr_rows', 'quickmenu_nr_resources',
             'xpp_stock_noise_quick_rows', 'xpp_stock_noise_quick_records'),
        ],
        rows={'recmenu_nr_rows': 9, 'quickmenu_nr_rows': 9},
        roles={'recmenu_nr_rows': (1, 2, -1, -1, -1), 'quickmenu_nr_rows': (-1, -1, -1, 4, -1)},
        likes=(0,),                    # stored 0 = -4
        excluded={'csave_nr_table': 'custom-setting editor: no C1-C7 snapshots on this body'}),
    'framing_guideline': dict(
        mod=FRAMING_MOD, property=FRAMING,
        headers=[
            ('setup_osd_frame_table', 'setup_osd_frame_rows', 'setup_osd_frame_resources',
             'xpp_stock_framing_guideline_rows', 'xpp_stock_framing_guideline_records'),
            ('mymenu_osd_frame_table', 'setup_osd_frame_rows', 'setup_osd_frame_resources',
             'xpp_stock_framing_guideline_rows', 'xpp_stock_framing_guideline_records'),
        ],
        rows={'setup_osd_frame_rows': 3},
        roles={'setup_osd_frame_rows': (2, -1, 1, -1, -1)},
        likes=(0,),                    # GRID 9; the mod tracks the live stock underlay
        excluded={}),
}
LIST_SIZE = 40                         # struct xpp_stock_list: 7 words, 7 chars, padding, order pointer
TABLES = (0xe60000, 0xed0000)      # the seg5 data that holds every menu table header

pytestmark = pytest.mark.skipif(available() is not None, reason=f'needs {FIRMWARE} and Arm GNU 13.2.Rel1')


def _build(directory):
    from decomp.tools import mod_sd_card_a7, mod_ninja_xpp
    generation = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (directory,), region='located-0', mode='image', nonce=None, target=FIRMWARE,
        layout_strict=True, library_root=mod_sd_card_a7.LIBS))
    manifest = json.loads((generation / 'manifest.json').read_text())
    return generation, manifest


def _target():
    return {k: int(v, 16) for k, v in json.loads(TARGET.read_text())['symbols'].items()}


def _base():
    from tools.sd_boot import xpp_mods
    try:
        base, _, _ = xpp_mods.base_image(FIRMWARE)
    except (OSError, KeyError) as error:
        pytest.skip(str(error))
    return base.data


@pytest.fixture(scope='module', params=sorted(BINDINGS))
def built(request):
    binding = BINDINGS[request.param]
    generation, manifest = _build(binding['mod'])
    return manifest, generation, request.param


def images(manifest, generation):
    """(origin, bytes) of every linked region; code and read-only data may differ."""
    return [(int(region['address'], 16), (generation / region['file']).read_bytes())
            for region in manifest['regions']]


def contents(images_, address, size):
    """The mod image's bytes at `address`, from whichever linked region holds them."""
    for origin, data in images_:
        if origin <= address and address + size <= origin + len(data):
            return data[address - origin:address - origin + size]
    raise AssertionError(f'mod address {address:#x}+{size:#x} is in no linked region')


def test_restated_rows_match_the_firmware(built):
    manifest, generation, name = built
    binding = BINDINGS[name]
    base, target = _base(), _target()
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    linked = images(manifest, generation)
    words = {int(w['address'], 16): w for w in manifest['words']}
    copy_hook = words[target['custom_profile_copy']]
    assert int(copy_hook['old'], 16) == 0xe92d48f0
    assert int(copy_hook['new'], 16) != 0xe92d48f0
    assert 'xpp_stock_profile_copy_chain' in symbols
    assert 'xpp_menu_stock_profile_copy_complete' in symbols
    for header, stock_rows, stock_records, rows, records in binding['headers']:
        count = binding['rows'][stock_rows]
        firmware = list(struct.unpack_from(f'<{2 * count + 2}I', base, target[stock_rows]))
        assert firmware[2 * count] == ROW_END, header
        restated = list(struct.unpack_from(f'<{2 * count + 2}I',
                                           contents(linked, symbols[rows], 4 * (2 * count + 2))))
        assert restated == firmware, header      # rows, then the end until extra rows are added
        for offset, old, new in ((0x10, stock_rows, rows), (0x14, stock_records, records)):
            assert struct.unpack_from('<I', base, target[header] + offset)[0] == target[old]
            word = words[target[header] + offset]
            assert (int(word['old'], 16), int(word['new'], 16)) == (target[old], symbols[new]), header


def test_label_words_are_the_firmware_rows_own(built):
    """The binding's lists, read from the card: each declared label word varies between the
    stock rows (a per-row word, not a title); a text word holds a message in the like rows;
    an icon, tile or badge word an icon ID in every row without a child (ACROS and
    MONOCHROME rows open a filter table, and their records hold only the title)."""
    manifest, generation, name = built
    binding = BINDINGS[name]
    base, target = _base(), _target()
    symbols = {key: int(value, 16) for key, value in manifest['symbols'].items()}
    linked = images(manifest, generation)
    setting, lists, count = struct.unpack_from(
        '<3I', contents(linked, symbols['xpp_stock_list_' + name], 12))
    assert setting == binding['property'] and count == len(binding['roles'])
    by_address = {address: key for key, address in target.items()}
    for n in range(count):
        stock_rows, stock_records, stock_count, capacity = struct.unpack_from(
            '<4I', contents(linked, lists + LIST_SIZE * n, 16))
        roles = struct.unpack_from('<5b', contents(linked, lists + LIST_SIZE * n + 28, 5))
        rows_name = by_address[stock_rows]
        assert roles == binding['roles'][rows_name] and stock_count == binding['rows'][rows_name]
        assert capacity >= 6
        records = [struct.unpack_from('<12I', base, stock_records + 48 * r) for r in range(stock_count)]
        keys = struct.unpack_from(f'<{2 * stock_count}I', base, stock_rows)
        likes = [keys[0::2].index(k) for k in binding['likes']]
        plain = [r for r in range(stock_count) if not keys[2 * r + 1]]
        text, second, *icons = roles
        for w in roles:
            if w >= 0:
                assert len({record[w] for record in records}) > 1, (rows_name, w)
        for w in (text, second):
            if w >= 0:
                assert all(records[k][w] and not ICON[0] <= records[k][w] <= ICON[1] for k in likes)
        for w in icons:
            if w >= 0:
                assert all(ICON[0] <= records[r][w] <= ICON[1] for r in plain), (rows_name, w)


@pytest.mark.parametrize('name', sorted(BINDINGS))
def test_every_table_of_the_property_is_bound(name):
    """Every seg5 header of the binding's property is bound, or excluded with a reason."""
    binding = BINDINGS[name]
    base, target = _base(), _target()
    found = set()
    for at in range(TABLES[0], TABLES[1], 4):
        _, prop, per_page, zero, _, rows, records, _ = struct.unpack_from('<HHIIIIII', base, at)
        if (prop == binding['property'] and zero == 0 and 0 < per_page < 20 and
                TABLES[0] <= rows < TABLES[1] and TABLES[0] <= records < TABLES[1]):
            found.add(at)
    excluded = {target[header] for header in binding['excluded']}
    assert excluded <= found
    assert found - excluded == {target[header] for header, *_ in binding['headers']}


def test_a_list_without_its_binding_fails_to_link(tmp_path):
    mod = tmp_path / 'unbound'
    shutil.copytree(MOD, mod)
    spec = json.loads((mod / 'mod.json').read_text())
    spec['name'] = 'unbound'
    spec['libs'].remove('menu-stock-choices/quality')
    (mod / 'mod.json').write_text(json.dumps(spec))
    with pytest.raises(Exception, match='xpp_stock_list_image_quality'):
        _build(mod)


def test_the_engine_alone_links_no_stock_list_code(tmp_path):
    _, manifest = _build(ENGINE_ONLY_MOD)
    target = _target()
    assert not [name for name in manifest['symbols']
                if name.startswith(('xpp_menu_stock_', 'xpp_stock_', 'x70_stock_choice_enroll',
                                    'x70_stock_choices', 'x70_settings_apply_stock'))]
    headers = {target[header] + offset for binding in BINDINGS.values()
               for header, *_ in binding['headers'] for offset in (0x10, 0x14)}
    assert not [w for w in manifest['words'] if int(w['address'], 16) in headers]


READERS = ('menu_row_info_shown_return', 'menu_list_cursor_shown_return')


BODY_READERS = ('ui_list_value_return', 'ui_item_film_value_return', 'ui_item_value_return')


def test_body_readers_return_from_ui_property_value():
    """xpp/value_readers.c: each declared reader is the return of a BL to ui_property_value
    whose result is moved out of r0 before r1 is read or overwritten."""
    base, target = _base(), _target()
    for name in BODY_READERS:
        site = target[name] - 4
        word, = struct.unpack_from('<I', base, site)
        assert word >> 24 == 0xeb, name                      # BL, always
        offset = (word & 0xffffff) << 2
        offset -= (offset & 0x2000000) << 1
        assert site + 8 + offset == target['ui_property_value'], name
        after, = struct.unpack_from('<I', base, target[name])
        assert after in (0xe1a04000, 0xe1a02000), (name, hex(after))   # mov r4, r0 / mov r2, r0


def test_readers_return_from_menu_shown_value():
    base, target = _base(), _target()
    for name in READERS:
        site = target[name] - 4
        word, = struct.unpack_from('<I', base, site)
        assert word >> 24 == 0xeb, name                      # BL, always
        offset = (word & 0xffffff) << 2
        offset -= (offset & 0x2000000) << 1
        assert site + 8 + offset == target['menu_shown_value'], name

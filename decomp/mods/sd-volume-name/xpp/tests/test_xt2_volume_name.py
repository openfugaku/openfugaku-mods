"""sd-volume-name on the X-T2 4.41: the mod card boots the strict graph board to REC with
every planned word in place (long branches, as the target's branch_reach is "long"), the
SAVE DATA SET-UP list gains FORMAT CARD NAME, and a format through the native menus labels
the boot sector, the backup boot sector and the root directory with the camera date.

The camera is the shared X-Processor Pro walkthrough driver (emulator.viewer.xpp): native
ADC keys only, no guest memory written. The stock reference is the same board started from
flash without the mod. The X-T2 format asks for the slot first (SLOT 1, the only card).
"""
import json
import struct
import sys
from datetime import datetime, timedelta
from pathlib import Path

import pytest

from tools import firmware_registry as registry

HERE = Path(__file__).resolve().parent

from decomp.mods.sd_volume_name.xpp.tests import card_camera  # noqa: E402

FIRMWARE = 'xt2-441'
LABEL = slice(0x47, 0x52)
# Page writes of one format of the profile's SD card through card_write_pages, observed on
# the strict X-T2 graph board (2026-11-13); the X-T20's 8 GB card takes 133.
FORMAT_WRITES = 143
MOD_ROW_KEY = 0x7f10      # lib/menu/xpp ENTRY_ITEM: the first mod row
STOCK_SAVE_ROWS = 8


def _unavailable():
    reason = card_camera.available()
    if reason:
        return reason
    if not registry.source_path(registry.load(FIRMWARE)).is_file():
        return 'X-T2 4.41 firmware is not provisioned'
    return None


pytestmark = pytest.mark.skipif(_unavailable() is not None,
                                reason='needs xt2-441 and Arm GNU 13.2.Rel1')


@pytest.fixture(scope='module')
def mod_card(tmp_path_factory):
    """The mod built for the X-T2 and composed into a card: (ELF symbols, card manifest, ffboot)."""
    from decomp.tools import mod_ninja_xpp
    from tools.sd_boot import xpp_mods
    root = tmp_path_factory.mktemp('sd-volume-name-xt2')
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request((card_camera.MOD,), target=FIRMWARE, region='located-0'))
    xpp_mods.compose_card(FIRMWARE, build, root / 'card')
    from elftools.elf.elffile import ELFFile
    with (build / 'mods.elf').open('rb') as stream:
        symbols = {symbol.name: symbol['st_value']
                   for symbol in ELFFile(stream).get_section_by_name('.symtab').iter_symbols() if symbol.name}
    return (symbols, json.loads((root / 'card/manifest.json').read_text()),
            (root / 'card/ffboot.bin').read_bytes())


def camera(tmp_path, card=None):
    """The X-T2 at REC, from the mod card or (card=None) from flash; its menu reader knows the
    card's declared word patches and data."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xpp.menus import XPPMenuGraph
    from emulator.viewer.xpp.walkthrough import XppCamera

    class Inventory:
        manifest = {'mode': 'stock'}

    catalog = CameraCatalog.load(FIRMWARE, entry=registry.load(FIRMWARE))
    cam = XppCamera(Inventory(), tmp_path, catalog=catalog, ffboot=None if card is None else card[2])
    if card is not None:
        cam.menu_graph = XPPMenuGraph(cam.board, cam.facts, labels=catalog.data['native_menu']['labels'],
                                      words=card[1]['words'], data=card[1]['region_data'])
    return cam


def word(cam, address):
    return struct.unpack('<I', bytes(cam.board.read_memory(address, 4, 0)))[0]


def number(value):
    return value if isinstance(value, int) else int(value, 0)


def sector(cam, block):
    return bytes(cam.board.native.card_medium('sd').sector(block))


def layout(cam):
    """MBR partition start, boot sector, backup boot sector and root directory sector."""
    mbr = sector(cam, 0)
    assert mbr[0x1fe:0x200] == b'\x55\xaa'
    start = struct.unpack_from('<I', mbr, 0x1be + 8)[0]
    boot = sector(cam, start)
    reserved, backup = struct.unpack_from('<H', boot, 0x0e)[0], struct.unpack_from('<H', boot, 0x32)[0]
    fat_size, root_cluster = struct.unpack_from('<I', boot, 0x24)[0], struct.unpack_from('<I', boot, 0x2c)[0]
    root = start + reserved + boot[0x10] * fat_size + (root_cluster - 2) * boot[0x0d]
    return dict(start=start, boot=boot, backup=sector(cam, start + backup), root_block=root,
                root=sector(cam, root))


def setup_root(cam):
    return cam.facts['menu_roots']['value']['roles']['setup']


def open_setup_row(cam, label):
    """SET UP, then the row captioned `label`; returns (set-up state, child state)."""
    from emulator.viewer.xpp.walkthrough import CURSOR_PRESS_INSTRUCTIONS
    state = cam._open_menu_root(setup_root(cam))
    rows = [cam.menu_graph.row_label(row) for row in state['table']['rows']]
    cam._move_menu_cursor(rows.index(label), CURSOR_PRESS_INSTRUCTIONS)
    sequence = cam._lcd_sequence()
    cam._press_menu_key('right')
    child = cam._wait_menu_state(lambda current: current['table']['address'] != state['table']['address'],
                                 label, after_sequence=sequence)
    return state, child


def tap(cam, control, settle):
    """One press and release, each returning once the stock scanner's key-event entry has it."""
    cam.set_input(control, 'pressed')
    cam.set_input(control, 'released')
    cam._run(settle)


def format_slot_1(cam):
    """SET UP > USER SETTING > FORMAT > SLOT 1, OK (the dialog's cursor starts on CANCEL), then
    run until the card writes stop. Returns the card write revisions before and after."""
    _, user = open_setup_row(cam, 'USER SETTING')
    assert user['cursor'] == 0                       # FORMAT is the first row
    tap(cam, 'menu_ok_button', 300_000_000)          # the slot choice
    tap(cam, 'menu_ok_button', 300_000_000)          # SLOT 1: FORMAT CARD IN SLOT 1, OK?
    tap(cam, 'selector_up_button', 200_000_000)      # CANCEL -> OK
    before = json.loads(cam.board.native.card_state('sd'))['revision']
    tap(cam, 'menu_ok_button', 0)
    last, quiet, spent = before, 0, 0
    while spent < 1_500_000_000:
        cam._run(10_000_000)
        spent += 10_000_000
        state = json.loads(cam.board.native.card_state('sd'))
        if state['revision'] == last:
            quiet += 1
        else:
            quiet, last = 0, state['revision']
        if last > before and quiet >= 5 and not state['busy']:
            return before, last
    raise AssertionError('the format wrote nothing to the card')


def expected_dates(cam, ffboot):
    seconds, ticks = card_camera.declared_clock(FIRMWARE, ffboot)
    now = seconds + cam.board.virtual_ticks // ticks
    return [(datetime(2000, 1, 1) + timedelta(seconds=now + day)).strftime('%Y-%m-%d ')
            for day in (0, 86_400)]


@pytest.fixture(scope='module')
def stock_format(tmp_path_factory):
    """The profile's card after a stock format from flash, without the mod: its sectors."""
    cam = camera(tmp_path_factory.mktemp('stock-format-xt2'))
    try:
        format_slot_1(cam)
        assert cam.board.failure is None
        return layout(cam)
    finally:
        cam.board.close()


def test_mod_card_boots_to_rec_with_its_long_branches_and_the_save_data_row(mod_card, tmp_path):
    symbols, card, _ = mod_card
    kinds = {number(row['address']): row['kind'] for row in card['words']}
    # Out of branch reach: the page-write entry and both boot sites become long branches.
    for site in (0xc69ec8, 0xcf7c94, 0xcf75b8):
        assert kinds[site] == 'long-branch', hex(site)
    cam = camera(tmp_path, mod_card)
    try:
        assert cam.mode() == cam.catalog.modes['record']
        assert {number(row['address']) for row in card['words']
                if word(cam, number(row['address'])) != number(row['new'])} == set()
        assert word(cam, symbols['xpp_boot_screen_on_done']) == 1
        assert word(cam, symbols['xpp_settings_start_errors']) == 0
        _, save = open_setup_row(cam, 'SAVE DATA SET-UP')
        keys = [row['value'] for row in save['table']['rows']]
        assert len(keys) == STOCK_SAVE_ROWS + 1 and keys[-1] == MOD_ROW_KEY, [hex(key) for key in keys]
        from emulator.viewer.xpp.walkthrough import CURSOR_PRESS_INSTRUCTIONS
        cam._move_menu_cursor(len(keys) - 1, CURSOR_PRESS_INSTRUCTIONS)
        cam._run(150_000_000)
        assert cam.menu_graph.current()['selected']['value'] == MOD_ROW_KEY
        assert cam.board.failure is None
    finally:
        cam.board.close()


def test_format_labels_the_card_with_the_date_and_matches_the_stock_format(mod_card, stock_format, tmp_path):
    symbols, card, ffboot = mod_card
    stock = stock_format
    assert stock['boot'][LABEL] == b'\x00' * 11
    assert not any(stock['root']), stock['root'][:32].hex()
    cam = camera(tmp_path, mod_card)
    try:
        before = layout(cam)
        format_slot_1(cam)
        after = layout(cam)
        label = after['boot'][LABEL]
        assert label.decode('ascii') in expected_dates(cam, ffboot), label
        assert after['backup'][LABEL] == label
        assert after['root'][:11] == label and after['root'][11] == 0x08
        assert not any(after['root'][12:32]), after['root'][:32].hex()
        assert after['start'] == before['start'] == stock['start']
        assert after['root_block'] == stock['root_block']
        for name in ('boot', 'backup'):
            masked = bytearray(after[name])
            masked[LABEL] = b'\x00' * 11
            assert bytes(masked) == stock[name], name
        assert word(cam, symbols['sd_volume_name_calls']) == FORMAT_WRITES
        assert word(cam, symbols['sd_volume_name_labeled']) == 2
        assert cam.mode() == cam.catalog.modes['record']
        assert cam.board.failure is None
    finally:
        cam.board.close()

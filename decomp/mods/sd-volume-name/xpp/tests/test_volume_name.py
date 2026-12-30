"""sd-volume-name on the X-T20: the formatter's page-write entry gets one entry
hook; a FAT32 format then labels the boot sector, the backup boot sector and the
root directory with the camera date.

Card mechanics, the menu path and the date source: `card_camera.py`. The stock
format in `stock_format` is the reference the mod must not change apart from the
label.
"""
import json
import sys
from pathlib import Path

import pytest

from tools import firmware_registry as registry

HERE = Path(__file__).resolve().parent

from decomp.mods.sd_volume_name.xpp.tests import card_camera  # noqa: E402

FIRMWARE = 'xt20-211'
LABEL = slice(0x47, 0x52)
# The stock formatter's writes through the page-write entry for one 8 GB FAT32
# format (xpro-lab docs/research/firmware/card-format.md, section 2).
STOCK_FORMAT_WRITES = 133
SETTINGS_PATH = '/FUJIMOD/SETTINGS.JSN'
SAVED_OFF = b'{"save_data": {"date_card_name": false}}'
ENABLED = 'save_data_date_card_name'
# Menu tables and rows on the way to SET UP > SAVE DATA SET-UP (the stock tables).
SETUP_TAB, SETUP_LIST, SAVE_ROW, SAVE_TAB = 5, 0xeb1858, 5, 0xeb6d80
SETUP_ROWS = 5            # 4 stock rows + CARD LABEL ON FORMAT
TAP = 9_000_000

pytestmark = pytest.mark.skipif(card_camera.available() is not None,
                                reason='needs xt20-211 and Arm GNU 13.2.Rel1')


def test_entry_hook_replaces_the_page_write_with_a_branch_into_the_region(mod_build):
    manifest, _ = mod_build
    region, = [row for row in manifest['regions'] if row['name'] == 'located-0']
    assert (region['name'], region['address']) == ('located-0', '0x2b70000')
    hook = next(word for word in manifest['words'] if word['name'] == 'card_write_pages_hook_entry')
    assert (hook['address'], hook['old'], hook['kind']) == ('0xc5fe60', '0xe92d4870', 'insn')
    # A branch to the entry thunk (a static function, no manifest symbol) in the region.
    word = int(hook['new'], 16)
    assert word >> 24 == 0xea
    offset = (word & 0xffffff) - ((word & 0x800000) << 1)
    target = 0xc5fe60 + 8 + offset * 4
    start = int(region['address'], 16)
    assert start <= target < start + int(region['size'])
    assert start <= int(manifest['symbols']['card_write_pages_hook'], 16) < start + int(region['size'])
    for name in ('sd_volume_name_calls', 'sd_volume_name_labeled'):
        address = int(manifest['symbols'][name], 16)
        assert any(int(row['address'], 16) <= address < int(row['address'], 16) + int(row['size'])
                   for row in manifest['regions'])
    assert json.loads((card_camera.MOD / 'mod.json').read_text())['targets'] == [FIRMWARE, 'xt2-441', 'x100f-212']

    # The sources name the stock function and the target symbols; no firmware
    # address or instruction word appears.
    from decomp.tools import mod_sd_card_a7
    _, _, mod = mod_sd_card_a7.toolchain_modules()
    source = card_camera.MOD / 'volume_name.c'
    assert mod.lint(source, source.read_text()) == []


def test_boot_to_rec_calls_the_hook_and_changes_no_write(mod_build):
    """Control: no format, so the handler may not answer or alter any write."""
    manifest, ffboot = mod_build
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    camera = card_camera.boot(FIRMWARE, ffboot)
    try:
        assert camera.mode() == camera.modes['rec']
        before = camera.card_layout()
        calls = camera.word(symbols['sd_volume_name_calls'])
        labeled = camera.word(symbols['sd_volume_name_labeled'])
        revision = camera.card_state()['revision']
        assert calls == 0, f'{calls} hook entries during the boot to REC'
        assert labeled == 0, f'answered {labeled} writes during boot'
        # The card the graph boots with is formatted on the host (OEM MSWIN4.1,
        # label CAMERA); the mod must leave it as it is.
        assert before['boot'][LABEL] == b'CAMERA     ', before['boot'][LABEL]
        assert before['boot'][3:11] == b'MSWIN4.1'
        assert before['root'][:11] == b'CAMERA     ' and before['root'][11] == 0x08
        print(f'\nboot to REC: hook entries {calls}, answered {labeled}, card writes {revision}')
    finally:
        camera.board.close()


def test_format_names_the_boot_sectors_and_the_root_directory(mod_build):
    manifest, ffboot = mod_build
    symbols = {name: int(value, 16) for name, value in manifest['symbols'].items()}
    camera = card_camera.boot(FIRMWARE, ffboot)
    try:
        before = camera.card_layout()
        dates = camera.expected_dates()
        camera.format()
        camera.wait_for_format()
        layout = camera.card_layout()
        calls = camera.word(symbols['sd_volume_name_calls'])
        labeled = camera.word(symbols['sd_volume_name_labeled'])

        label = layout['boot'][LABEL]
        assert label.decode('ascii') in [date + ' ' for date in dates], (label, dates)
        assert layout['backup'][LABEL] == label
        assert layout['backup'] == layout['boot']
        assert layout['root'][:11] == label
        assert layout['root'][11] == 0x08
        assert not any(layout['root'][12:]), layout['root'][12:64].hex()
        assert layout['start'] == before['start']
        assert calls == STOCK_FORMAT_WRITES, f'{calls} hook entries for one format'
        assert labeled == 2, f'{labeled} boot-sector writes answered'
    finally:
        camera.board.close()


def test_formatted_boot_sector_matches_the_stock_format_apart_from_the_label(mod_build, stock_format):
    manifest, ffboot = mod_build
    stock = stock_format
    assert stock['boot'][LABEL] == b'\x00' * 11
    assert not any(stock['root']), stock['root'][:32].hex()

    camera = card_camera.boot(FIRMWARE, ffboot)
    try:
        dates = camera.expected_dates()
        camera.format()
        camera.wait_for_format()
        layout = camera.card_layout()
        label = layout['boot'][LABEL]
        assert label.decode('ascii') in [date + ' ' for date in dates]
        assert layout['start'] == stock['start']
        masked = bytearray(layout['boot'])
        masked[LABEL] = b'\x00' * 11
        assert bytes(masked) == stock['boot']
        backup = bytearray(layout['backup'])
        backup[LABEL] = b'\x00' * 11
        assert bytes(backup) == stock['backup']
        assert layout['root_block'] == stock['root_block']
        assert layout['root'][:11] == label and layout['root'][11] == 0x08
    finally:
        camera.board.close()


def symbols_of(manifest):
    return {name: int(value, 16) for name, value in manifest['symbols'].items()}


def wait_for(camera, condition):
    for _ in range(60):
        if condition():
            return True
        camera.run(20_000_000)
    return condition()


def move_to(camera, row):
    for _ in range((row - camera.menu_state()[2]) % camera.menu_state()[3]):
        camera.step('DOWN', hold=TAP)
    assert camera.menu_state()[2] == row


def test_row_switches_off_and_the_value_is_saved_to_the_card(mod_build):
    """ON by default; OFF through the row, saved once the camera is idle in REC again."""
    manifest, ffboot = mod_build
    enabled = symbols_of(manifest)[ENABLED]
    camera = card_camera.boot(FIRMWARE, ffboot)
    try:
        assert camera.word(enabled) == 1
        camera.step('EXE_M')
        camera.step('LEFT')
        for _ in range(SETUP_TAB):
            camera.step('DOWN')
        camera.step('RIGHT')
        assert camera.menu_state()[0] == SETUP_LIST
        move_to(camera, SAVE_ROW)
        camera.step('RIGHT')
        assert camera.menu_state()[0] == SAVE_TAB
        assert camera.menu_state()[3] == SETUP_ROWS
        move_to(camera, SETUP_ROWS - 1)
        resources = camera.word(SAVE_TAB + 0x14)
        tag = camera.word(resources + (SETUP_ROWS - 1) * 48 + 8)
        assert tag >> 24 == 0xfe
        label = symbols_of(manifest)['xpp_menu_labels'] + (tag & 0xffffff) * 32
        assert bytes(camera.board.read_physical(label, 32)).split(b'\0', 1)[0] == b'CARD LABEL ON FORMAT'
        camera.step('RIGHT', hold=TAP)
        camera.step('UP', hold=TAP)
        camera.step('EXE_M', hold=TAP)
        assert camera.word(enabled) == 0
        for _ in range(8):
            if not camera.menu_state()[4]:
                break
            camera.step('DISP_B', hold=TAP)
        assert not camera.menu_state()[4], 'the menu stays open'
        # The card's tree cannot be read while the camera uses the card.
        assert wait_for(camera, lambda: not camera.card_state()['busy'] and SETTINGS_PATH in camera.files())
        document = bytes(camera.board.native.card_read('sd', SETTINGS_PATH.lstrip('/')))
        assert json.loads(document) == {'save_data': {'date_card_name': False}}
    finally:
        camera.board.close()


def test_saved_off_is_loaded_and_the_format_stays_stock(mod_build, stock_format):
    """OFF from the card: a format matches stock, and it erases the settings file."""
    manifest, ffboot = mod_build
    symbols = symbols_of(manifest)
    camera = card_camera.boot_seeded(FIRMWARE, ffboot, {SETTINGS_PATH.lstrip('/'): SAVED_OFF})
    try:
        assert wait_for(camera, lambda: camera.word(symbols[ENABLED]) == 0)
        camera.format()
        camera.wait_for_format()
        layout = camera.card_layout()
        assert camera.word(symbols['sd_volume_name_labeled']) == 0
        assert layout['boot'] == stock_format['boot']
        assert layout['backup'] == stock_format['backup']
        assert layout['root'] == stock_format['root']
        assert SETTINGS_PATH not in camera.files()
        assert camera.word(symbols[ENABLED]) == 0
    finally:
        camera.board.close()

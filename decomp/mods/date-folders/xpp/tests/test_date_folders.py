"""The date-folders X-T20 prototype: hook words, the OFF control, the SET-UP row and stills.

One strict graph-board boot per case (each about two minutes). Every card is
seeded before the first instruction; the camera date on this board is
2026-10-29 (the calendar fields at 0x00fdaccc read back year 26, month 10,
day 29).

`test_off_matches_stock` runs one still on a stock card and one on the
prototype's card with the setting OFF and compares the names.
`test_setup_row_switches_on_and_stills_use_a_dated_folder` selects ON through
SET UP > SAVE DATA SET-UP with native keys. The ON behavior is also covered
through the exported setting, which is what the menu writes.
`test_today_folder_continues_after_mount` boots a card whose newest folder is
today's dated folder: the still continues it (2002, then 2003) and OFF leaves
it for a plain stock folder.
"""
import json
from pathlib import Path

import pytest

from decomp.mods.date_folders.xpp.tests.date_folders_camera import Camera, JPEG, MOD, available, build_card  # noqa: E402

pytestmark = pytest.mark.skipif(available() is not None,
                               reason='needs xt20-211 and Arm GNU 13.2.Rel1')

FIRMWARE = 'xt20-211'
DOOR = ('0xce1858', 0xe92d48f0)
YESTERDAY = 'DCIM/101_1028/DSCF1001.JPG'
PLAIN = 'DCIM/100_FUJI/DSCF0001.JPG'
TODAY = 'DCIM/102_1029/DSCF2001.JPG'
PLAIN_TODAY_NUMBER = 'DCIM/102_FUJI/DSCF2001.JPG'
STOCK_FIRST = '/DCIM/102_FUJI/DSCF2001.JPG'
DATED_FIRST = '/DCIM/102_1029/DSCF2001.JPG'
DATED_SECOND = '/DCIM/102_1029/DSCF2002.JPG'
CONTINUED_SECOND = '/DCIM/102_1029/DSCF2002.JPG'
CONTINUED_THIRD = '/DCIM/102_1029/DSCF2003.JPG'
CONTINUED_OFF = '/DCIM/103_FUJI/DSCF3001.JPG'
PLAIN_NEW = ['/DCIM/101_1029/DSCF1001.JPG', '/DCIM/101_1029/DSCF1002.JPG']
PLAIN_AFTER = ['/DCIM/103_1029/DSCF3001.JPG', '/DCIM/103_1029/DSCF3002.JPG']
OFF_NEW = '/DCIM/103_FUJI/DSCF3001.JPG'
SETTINGS_PATH = '/FUJIMOD/SETTINGS.JSN'
SAVED_ON = b'{\n  "save_data": {\n    "date_folders": true\n  }\n}\n'
CONTEXT, SUFFIX = 0x33ff000, 0x216e
LARGEST_MATCHING = 0x214c
NODE = 0x113a880
TAP = 9_000_000
SETUP_TAB, SETUP_LIST, SAVE_ROW = 5, 0xeb1858, 5
SAVE_TAB = 0xeb6d80
SETUP_ROWS = 5            # 4 stock rows + DATE FOLDERS


def menu_state(camera):
    return [camera.word(NODE + offset) for offset in (0, 4, 8, 0x10)] + [camera.word(NODE + 0x850) & 0xff]


def step(camera, key, hold=15_000_000):
    before = menu_state(camera)
    camera.press(key, hold=hold, until=lambda: menu_state(camera) != before)


def tap(camera, key):
    step(camera, key, hold=TAP)


def move_to(camera, row):
    for _ in range((row - camera.word(NODE + 8)) % camera.word(NODE + 0x10)):
        tap(camera, 'DOWN')
    assert camera.word(NODE + 8) == row


def leave_menu(camera):
    for _ in range(8):
        if not camera.word(NODE + 0x850) & 0xff:
            return
        tap(camera, 'DISP_B')
    assert not camera.word(NODE + 0x850) & 0xff, 'the menu stays open'


def open_date_folders(camera):
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB):
        step(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    move_to(camera, SAVE_ROW)
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SAVE_TAB
    assert camera.word(NODE + 0x10) == SETUP_ROWS
    move_to(camera, SETUP_ROWS - 1)
    resources = camera.word(SAVE_TAB + 0x14)
    assert menu_label(camera, resources + (SETUP_ROWS - 1) * 48 + 8) == 'FOLDER BY DATE'


def menu_label(camera, resource_word):
    tag = camera.word(resource_word)
    assert tag >> 24 == 0xfe
    label = camera.symbols['xpp_menu_labels'] + (tag & 0xffffff) * 32
    return camera.bytes(label, 32).split(b'\0', 1)[0].decode()


def boot(files, *, stock, root):
    board, options, symbols, manifest = build_card(root, files, stock=stock)
    camera = Camera(board, options, symbols)
    camera.manifest = manifest
    camera.root = root
    assert camera.wait_mode('rec', 700_000_000), 'REC not reached'
    camera.run(400_000_000)
    return camera


@pytest.fixture(scope='module')
def stock_run(tmp_path_factory):
    camera = boot({YESTERDAY: JPEG}, stock=True, root=tmp_path_factory.mktemp('xt20-df-stock'))
    try:
        camera.shot = camera.shoot()
        yield camera
    finally:
        camera.board.close()


@pytest.fixture(scope='module')
def off_run(tmp_path_factory):
    camera = boot({YESTERDAY: JPEG}, stock=False, root=tmp_path_factory.mktemp('xt20-df-off'))
    try:
        yield camera
    finally:
        camera.board.close()


@pytest.fixture(scope='module')
def menu_run(tmp_path_factory):
    """Its own board: the SAVE-list walk currently ends in a strict flash-model refusal that
    leaves the board unusable for later runs."""
    camera = boot({YESTERDAY: JPEG}, stock=False, root=tmp_path_factory.mktemp('xt20-df-menu'))
    try:
        yield camera
    finally:
        camera.board.close()


@pytest.fixture(scope='module')
def seeded_run(tmp_path_factory):
    """A card that already holds the saved setting: the next start loads it."""
    camera = boot({YESTERDAY: JPEG, SETTINGS_PATH.lstrip('/'): SAVED_ON}, stock=False,
                  root=tmp_path_factory.mktemp('xt20-df-seeded'))
    try:
        yield camera
    finally:
        camera.board.close()


@pytest.fixture(scope='module')
def on_run(tmp_path_factory):
    camera = boot({YESTERDAY: JPEG}, stock=False, root=tmp_path_factory.mktemp('xt20-df-on'))
    try:
        yield camera
    finally:
        camera.board.close()


@pytest.fixture(scope='module')
def format_run(tmp_path_factory):
    camera = boot({PLAIN: JPEG}, stock=False, root=tmp_path_factory.mktemp('xt20-df-format'))
    try:
        yield camera
    finally:
        camera.board.close()


@pytest.fixture(scope='module')
def plain_run(tmp_path_factory):
    camera = boot({PLAIN: JPEG}, stock=False, root=tmp_path_factory.mktemp('xt20-df-plain'))
    try:
        yield camera
    finally:
        camera.board.close()


@pytest.fixture(scope='module')
def continue_run(tmp_path_factory):
    """Newest folder is today's dated one: the stills must continue it."""
    camera = boot({PLAIN: JPEG, TODAY: JPEG}, stock=False,
                  root=tmp_path_factory.mktemp('xt20-df-continue'))
    try:
        yield camera
    finally:
        camera.board.close()


@pytest.fixture(scope='module')
def plain_number_run(tmp_path_factory):
    """Newest folder is a plain _FUJI folder with the same number: a new dated folder."""
    camera = boot({PLAIN: JPEG, PLAIN_TODAY_NUMBER: JPEG}, stock=False,
                  root=tmp_path_factory.mktemp('xt20-df-plain-number'))
    try:
        yield camera
    finally:
        camera.board.close()


def test_build_hook_words():
    """The build hooks the still-name doorway with the stock first word."""
    from decomp.tools import mod_ninja_xpp
    build = mod_ninja_xpp.build(mod_ninja_xpp.Request(
        (MOD,), target=FIRMWARE, mode='image', region='located-0'))
    manifest = json.loads((build / 'manifest.json').read_text())
    hook = [word for word in manifest['words'] if word['address'] == DOOR[0]]
    assert hook, 'no hook at the still-name doorway'
    assert hook[0]['kind'] == 'insn'
    assert int(hook[0]['old'], 16) == DOOR[1]
    assert [mod['name'] for mod in manifest['mods']][-1] == 'date-folders-xt20'
    assert int(manifest['regions'][0]['address'], 16) == 0x2b70000
    assert int(manifest['regions'][0]['size']) <= 0x90000


def test_off_matches_stock(stock_run, off_run):
    """OFF: the prototype's still makes the same name as an unmodified camera."""
    assert off_run.enabled == 0
    shot = off_run.shoot()
    assert shot == stock_run.shot == [STOCK_FIRST]


def test_setup_row_switches_on_and_stills_use_a_dated_folder(menu_run):
    """ON through SET UP > SAVE DATA SET-UP; one still opens NNN_MMDD, the next stays there."""
    camera = menu_run
    assert camera.enabled == 0
    open_date_folders(camera)
    tap(camera, 'RIGHT')
    popup = camera.word(NODE)
    resources = camera.word(popup + 0x14)
    assert [menu_label(camera, resources + index * 48 + 4) for index in range(2)] == ['OFF', 'ON']
    assert camera.word(NODE + 8) == 0
    tap(camera, 'DOWN')
    tap(camera, 'EXE_M')
    assert camera.enabled == 1
    leave_menu(camera)
    assert camera.shoot() == [DATED_FIRST]
    assert camera.shoot() == [DATED_SECOND]
    # The change is saved to the card once the camera is idle in REC (lib/save-data).
    for _ in range(60):
        if SETTINGS_PATH in camera.files():
            break
        camera.run(20_000_000)
    document = bytes(camera.board.native.card_read('sd', SETTINGS_PATH.lstrip('/')))
    assert json.loads(document) == {'save_data': {'date_folders': True}}


def test_a_saved_setting_is_loaded_at_the_next_start(seeded_run):
    """FUJIMOD/SETTINGS.JSN with save_data.date_folders true: ON after REC, without the menu."""
    camera = seeded_run
    for _ in range(60):
        if camera.enabled:
            break
        camera.run(20_000_000)
    assert camera.enabled == 1
    assert camera.shoot() == [DATED_FIRST]


def test_on_by_setting_uses_a_dated_folder(on_run):
    """The setting the menu writes: the first still opens NNN_MMDD, the next stays there."""
    camera = on_run
    camera.set_enabled(1)
    assert camera.shoot() == [DATED_FIRST]
    assert camera.shoot() == [DATED_SECOND]
    assert camera.bytes(CONTEXT + SUFFIX, 5) == b'_1029'
    # Stock records the dated folder it created as the drive's largest matching one.
    assert camera.word(CONTEXT + LARGEST_MATCHING) == 102


def test_plain_newest_folder_gets_a_new_number(plain_run):
    """A plain _FUJI folder is not reused with today's suffix: the day opens folder 101."""
    camera = plain_run
    camera.set_enabled(1)
    assert camera.shoot() == [PLAIN_NEW[0]]
    assert camera.shoot() == [PLAIN_NEW[1]]
    assert not any(path.startswith('/DCIM/100_1029') for path in camera.files())


def test_format_does_not_enter_the_still_name_hook(format_run):
    """SET UP > USER SETTING > FORMAT: the dialog's OK erases the card; the hook is not entered."""
    camera = format_run
    assert camera.word(camera.symbols['date_folders_calls']) == 0
    step(camera, 'EXE_M')
    step(camera, 'LEFT')
    for _ in range(SETUP_TAB):
        step(camera, 'DOWN')
    step(camera, 'RIGHT')
    assert camera.word(NODE) == SETUP_LIST
    step(camera, 'RIGHT')                       # USER SETTING -> SETUP_BASE_TBL
    camera.press('RIGHT', hold=15_000_000, after=400_000_000)   # FORMAT dialog
    camera.press('UP', hold=15_000_000, after=300_000_000)      # OK
    camera.press('EXE_M', hold=15_000_000, after=500_000_000)   # erase
    camera.run(2_000_000_000)
    assert camera.files() == []
    assert camera.word(camera.symbols['date_folders_calls']) == 0


def test_off_restores_the_stock_suffix_and_opens_a_stock_folder(on_run):
    """OFF after ON stills: stock's suffix comes back and the next folder is a plain one."""
    camera = on_run
    camera.set_enabled(0)
    assert camera.shoot() == [OFF_NEW]
    assert camera.bytes(CONTEXT + SUFFIX, 5) == b'_FUJI'


def test_today_folder_continues_after_mount(continue_run):
    """A newest folder named NNN_MMDD is carried on (2002, then 2003); OFF leaves it."""
    camera = continue_run
    camera.set_enabled(1)
    assert camera.shoot() == [CONTINUED_SECOND]
    assert camera.word(camera.symbols['date_folders_continued']) == 102
    # Kept after the name build: the same state stock leaves after creating the folder.
    assert camera.word(CONTEXT + LARGEST_MATCHING) == 102
    assert camera.shoot() == [CONTINUED_THIRD]
    assert camera.word(camera.symbols['date_folders_continued']) == 102
    camera.set_enabled(0)
    assert camera.shoot() == [CONTINUED_OFF]


def test_plain_folder_with_the_day_number_gets_a_new_dated_folder(plain_number_run):
    """A plain _FUJI newest folder is not continued: the day opens folder 103."""
    camera = plain_number_run
    camera.set_enabled(1)
    assert camera.shoot() == [PLAIN_AFTER[0]]
    assert camera.word(camera.symbols['date_folders_continued']) == 0
    assert camera.shoot() == [PLAIN_AFTER[1]]

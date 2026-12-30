"""X-S10 3.11: SET UP > SAVE DATA SET-UP > SELECT FOLDER > CREATE FOLDER from the Focal menu, checked on the SD card.

Stock's own screen on the same card and emulator (no mods, 2026-12-25; DCIM/100_FUJI with one photo): CREATE FOLDER
opens stock's keyboard on "101" (dim, the number after the highest folder in use, or 100 on a card without folders)
and _FUJI. SET with ABCDE stores the five characters (UI_SETP 0x743) and hands "101ABCDE" to 0x0219b064, which names
the folder of the next picture: number 0x01954e88, characters 0x019e5638. The Focal keyboard stored the setting only,
so no folder came of it and the next photo went on in 100_FUJI."""
import struct
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files, still_capture_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from . import text_keyboard as keyboard
from .stock_handoff import leave_stock, stock_shows

hero = import_module('decomp.mods.date-folders.walkthroughs.date_folders')
folders = import_module('decomp.mods.date-folders.xs10.walkthroughs.menu')

NAME = 'CREATE FOLDER'
NEXT_NUMBER, NEXT_NAME = 0x01954e88, 0x019e5638
AUTO_POWER_OFF = 0x01b60504 + 0x1a8     # its choice in stock's live settings bank
CARD_DRIVE = 0x00e82194                 # stock's card driver: the drive it has open, -1 for none
UI_SETP_SELECT_FOLDER = 0x74a           # stock's list of the card's folders
PHOTO = next(iter(hero.EARLIER.values()))


def _next(camera):
    """The folder stock was told to store the next picture in: (number, characters)."""
    return struct.unpack('<H', camera.read(NEXT_NUMBER, 2))[0], bytes(camera.read(NEXT_NAME, 5))


def _to_rows(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'SAVE DATA SET-UP')
    nav.enter_group(camera, 'SELECT FOLDER')


def _leave(camera):
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)


def _stay_on(camera, guide):
    """SET UP > POWER MANAGEMENT > AUTO POWER OFF > OFF, the last of its six choices: typing and photographs take the
    emulated camera longer than its default allows."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'POWER MANAGEMENT')
    opened = nav.open_picker(camera, 'AUTO POWER OFF')
    assert opened.choices == 6, opened.choices
    with guide.step('Set AUTO POWER OFF to OFF'):
        nav.apply_choice(camera, 5)
    assert camera.read(AUTO_POWER_OFF, 1)[0] == 5, camera.read(AUTO_POWER_OFF, 1)
    _leave(camera)


def _open(camera, number):
    """MENU/OK on CREATE FOLDER: the keyboard, with stock's number in front of the text."""
    keyboard._open(camera, NAME)
    shown = keyboard._state(camera)['prefix']
    assert shown == number, (shown, number)


@still_capture_inputs
@card_files(hero.EARLIER)
@walkthrough('CREATE FOLDER makes the folder the next photos go to on the X-S10', role='test')
def create_folder(camera, guide):
    camera.prepare_still_capture()
    _stay_on(camera, guide)
    camera.start_scene()
    earlier = {'100_FUJI': ['DSCF0001.JPG']}
    assert folders._dcim(camera) == earlier, folders._dcim(camera)
    before = _next(camera)

    _to_rows(camera)
    depth = nav.state(camera).depth
    _open(camera, '101')
    keyboard._press(camera, 'back', lambda: keyboard._opened(camera) == 0, 'the keyboard to close')
    assert _next(camera) == before, (before, _next(camera))
    _open(camera, '101')
    keyboard._type(camera, 'abcde')
    with guide.step('CREATE FOLDER: folder number 101, type ABCDE'):
        pass
    keyboard._confirm(camera, depth)
    assert _next(camera) == (101, b'ABCDE'), _next(camera)
    _leave(camera)
    folder, first, _ = folders._shoot(camera, guide, 'Take a photo')
    with guide.step(f'The photo is in DCIM/{folder} on the SD card'):
        assert folder == '101ABCDE', folder
        assert folders._dcim(camera) == {**earlier, folder: [first]}, folders._dcim(camera)

    # The same name again is the next number, as on stock's screen.
    _to_rows(camera)
    _open(camera, '102')
    assert keyboard._state(camera)['text'] == 'ABCDE', keyboard._state(camera)['text']
    keyboard._confirm(camera, depth)
    _leave(camera)
    second, photo, _ = folders._shoot(camera, guide, 'Create ABCDE again and take a photo')
    made = {**earlier, folder: [first], second: [photo]}
    assert second == '102ABCDE' and folders._dcim(camera) == made, (second, folders._dcim(camera))

    # DATE FOLDERS goes on from there, and SELECT FOLDER's own list still opens.
    folders._choose(camera, guide, folders.ON)
    day, dated, name = folders._shoot(camera, guide, 'Take a photo with DATE FOLDERS on')
    assert day == '103' + name, (day, name)
    assert folders._dcim(camera) == {**made, day: [dated]}, folders._dcim(camera)
    folders._choose(camera, guide, folders.OFF)
    _to_rows(camera)
    nav.goto_row(camera, 'SELECT FOLDER')
    handoff.press_ok(camera, lambda: stock_shows(camera, UI_SETP_SELECT_FOLDER), "stock's SELECT FOLDER list")
    with guide.step("MENU/OK on SELECT FOLDER: stock's list of the card's folders"):
        pass
    leave_stock(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


def _dimmed(camera):
    current = nav.state(camera)
    return camera.read(nav.local_symbol(camera, 'xt3_row_dimmed') + current.row - current.top, 1) != b'\0'


@card_files({'DCIM/999_ZZZZ/DSCF0001.JPG': PHOTO})
@walkthrough('CREATE FOLDER stays shut when folder 999 is in use on the X-S10', role='test')
def no_number_left(camera, guide):
    """Stock greys the row on this card and its cursor passes it (stock boot of this emulator). The Focal cursor lands
    on the row, which then looks like any row under the cursor; its dimmed flag is what the guide reads."""
    before = _next(camera)
    _to_rows(camera)
    nav.goto_row(camera, NAME)
    with guide.step('CREATE FOLDER with folder 999 on the card'):
        assert _dimmed(camera)
    camera.press('menu_ok', until=False)
    camera._run_for(300_000_000)
    assert keyboard._opened(camera) == 0 and nav.page_open(camera), 'MENU/OK opened the dimmed row'
    assert _next(camera) == before, (before, _next(camera))
    assert set(folders._dcim(camera)) == {'999_ZZZZ'}, folders._dcim(camera)
    _leave(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


@card_files(hero.EARLIER)
@walkthrough('CREATE FOLDER says so when the card cannot be read on the X-S10', role='test')
def card_unreadable(camera, guide):
    """The card stops answering while the keyboard is open. The emulated camera's card cannot be taken out, so the
    guide clears the card driver's drive number: every call of the driver then answers an error (0x00e30ef0)."""
    before = _next(camera)
    _to_rows(camera)
    _open(camera, '101')
    keyboard._type(camera, 'abcde')
    keyboard._focus(camera, keyboard._kind(camera, keyboard.KEY_RETURN))
    alerting = lambda: keyboard._state(camera)['alerting']
    drive = bytes(camera.read(CARD_DRIVE, 4))
    camera.board.write_memory(CARD_DRIVE, b'\xff' * 4)
    try:
        keyboard._press(camera, 'menu_ok', alerting, 'the refusal')
    finally:
        camera.board.write_memory(CARD_DRIVE, drive)
    with guide.step('OK while the card cannot be read: the keyboard says so and keeps the text'):
        assert keyboard._opened(camera) == 1 and _next(camera) == before, (before, _next(camera))
    keyboard._press(camera, 'menu_ok', lambda: not alerting(), 'the keyboard to go on')
    keyboard._press(camera, 'back', lambda: keyboard._opened(camera) == 0, 'the keyboard to close')
    assert _next(camera) == before, (before, _next(camera))
    assert camera.focal_health().error == 0, camera.focal_health()

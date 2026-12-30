"""X-E4 2.01: the text keyboard over the Focal menu, SET UP > SAVE DATA SET-UP, by the focus stick and MENU/OK.

The keys are typed by the X-S10 guide's own helpers (xs10/walkthroughs/text_keyboard.py): the page and its keyboard
are the same code on both bodies. What is stored is read where stock's string store (0x010b3314) keeps it in bank 0 of
its live settings (0x01a4678c): UI_SETP_FILE_NAME_ADOBERGB 0x726, four bytes at +0x4b4 (its first byte, the "_", is kept
as on stock's keyboard), and UI_SETP_ARTIST 0x4cb from +0x73d. CREATE FOLDER also names the folder of the next picture,
as the SET key of stock's own screen does (0x01fb32a4 calls 0x02055618): its number and its five characters."""
import struct
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import card_files

from emulator.viewer.xe4_201 import focal_nav as nav

keyboard = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.text_keyboard')
hero = import_module('decomp.mods.date-folders.walkthroughs.date_folders')

BANK = 0x01a4678c
ADOBE_RGB, AUTHOR = BANK + 0x4b4, BANK + 0x73d
NEXT_NUMBER, NEXT_NAME = 0x0184c2c8, 0x018d7fb8


def _save_data(camera, group):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'SAVE DATA SET-UP')
    nav.enter_group(camera, group)


def _leave(camera):
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough('Type a file name prefix and the author\'s name in the text keyboard on the X-E4', role='test')
def names(camera, guide):
    _save_data(camera, 'EDIT FILE NAME')
    before = bytes(camera.read(ADOBE_RGB, 8))
    keyboard._open(camera, 'AdobeRGB')
    with guide.step('Press MENU/OK on AdobeRGB to open the keyboard'):
        pass
    keyboard._type(camera, 'abc')
    keyboard._confirm(camera, nav.state(camera).depth)
    stored = bytes(camera.read(ADOBE_RGB, 8))
    with guide.step('Type ABC and choose the return key to keep the name'):
        assert stored == before[:1] + b'ABC' + before[4:], (before, stored)
    nav.leave_group(camera)
    nav.enter_group(camera, 'COPYRIGHT INFO')
    keyboard._open(camera, "ENTER AUTHOR'S INFO")
    keyboard._type(camera, 'ab')
    keyboard._confirm(camera, nav.state(camera).depth)
    with guide.step("Type ab as the author's name"):
        assert bytes(camera.read(AUTHOR, 3)) == b'ab\0', camera.read(AUTHOR, 3)
    _leave(camera)


@card_files(hero.EARLIER)
@walkthrough('CREATE FOLDER names the folder of the next picture on the X-E4', role='test')
def create_folder(camera, guide):
    _save_data(camera, 'SELECT FOLDER')
    keyboard._open(camera, 'CREATE FOLDER')
    keyboard._type(camera, 'abcde')
    with guide.step('Choose CREATE FOLDER and type ABCDE'):
        pass
    keyboard._confirm(camera, nav.state(camera).depth)
    named = struct.unpack('<H', camera.read(NEXT_NUMBER, 2))[0], bytes(camera.read(NEXT_NAME, 5))
    with guide.step('Choose the return key: the next picture goes to 101ABCDE'):
        assert named == (101, b'ABCDE'), named
    _leave(camera)

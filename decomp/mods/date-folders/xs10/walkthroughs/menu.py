"""X-S10 3.11: SET UP > SAVE DATA SET-UP > DATE FOLDERS in the Focal menu.

`date_folders_row` chooses every value through the keypad. The X-S10 compiles the X-E4's Focal page, and its
navigation is the X-E4's (`emulator.viewer.xs10_311.focal_nav`), so the X-E4 guide's steps and checks run there
unchanged; only the guide this body reports is its own.

`daily_folders` checks what the row does to photographs, on the SD card's own FAT. The card starts with a photograph
of an earlier day in DCIM/100_FUJI. The camera clock is first set to a date whose month and day differ (SET UP > USER
SETTING > DATE/TIME; the emulated clock starts on 1 January). With DATE FOLDERS ON two photographs land in
DCIM/101_MMDD, MMDD being the capture date stock wrote into each JPEG; with it OFF the next one lands in
DCIM/102_FUJI, stock's own name.

The still path is the declared still-develop stand-in with no lens (the X-S10 adapter's still setup). The sensor
frame is the declared scene; only the files' places and their Exif dates are checked."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardFiles
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.photos import capture_time

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511 import focal_date_time

shared = import_module('decomp.mods.date-folders.xe4.walkthroughs.menu')
hero = import_module('decomp.mods.date-folders.walkthroughs.date_folders')
actions = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.stock_actions')

ON, OFF = 0, 1          # the row's choices in order (xp4/date_folders.c)


@walkthrough('Choose DATE FOLDERS on the X-S10', role='test')
def date_folders_row(camera, guide):
    shared.date_folders_row(camera, guide)


def _dcim(camera):
    """{folder: its file names} of the SD card's DCIM folder, from the card's FAT."""
    entries = CardFiles.for_board(camera.board).tree()['entries']
    dcim, = (entry for entry in entries if entry['name'].upper() == 'DCIM')
    return {folder['name']: sorted(entry['name'] for entry in folder['children'])
            for folder in dcim['children'] if folder['kind'] == 'directory'}


def _choose(camera, guide, index):
    nav.apply_menu_choice(camera, guide, hero.ITEM, index, hero.LABELS[index])
    assert camera.mod_value('save_data_date_folders') == (index == ON), hero.LABELS[index]


def _shoot(camera, guide, text):
    """One photograph: (its folder's name, its file name, _MMDD of the capture date stock wrote into it)."""
    with guide.step(text):
        photo = camera.take_photo()
    folder, name = photo['path'].removeprefix('C:/DCIM/').split('/')
    return folder, name, capture_time(camera.card_file(photo['path'])).strftime('_%m%d')


@still_capture_inputs
@card_files(hero.EARLIER)
@walkthrough('DATE FOLDERS saves each day in its own folder on the X-S10', role='test')
def daily_folders(camera, guide):
    camera.prepare_still_capture()
    camera.start_scene()
    earlier = {'100_FUJI': ['DSCF0001.JPG']}
    assert _dcim(camera) == earlier, _dcim(camera)

    actions._to_row(camera, 'USER SETTING', 'DATE/TIME')
    date = ' '.join(focal_date_time.set_date(camera, nav, (1, 2, 4))[:3])
    with guide.step(f'Set DATE/TIME to {date}'):
        pass
    nav.leave_group(camera)
    _choose(camera, guide, ON)
    nav.close_page(camera)
    folder, first, day = _shoot(camera, guide, 'Take the first photo of the day with DATE FOLDERS on')
    assert folder == '101' + day, (folder, day)
    again, second, day = _shoot(camera, guide, 'Take another photo')
    assert again == folder == '101' + day and second != first, (again, second, day)
    assert day[1:3] != day[3:], day
    with guide.step(f'Both photos are in DCIM/{folder} on the SD card'):
        assert _dcim(camera) == {**earlier, folder: sorted((first, second))}, _dcim(camera)

    _choose(camera, guide, OFF)
    stock, third, _ = _shoot(camera, guide, 'Take a photo with DATE FOLDERS off')
    with guide.step(f'The photo is in DCIM/{stock} on the SD card'):
        assert stock == '102_FUJI', stock
        assert _dcim(camera) == {**earlier, folder: sorted((first, second)), stock: [third]}, _dcim(camera)
    assert camera.focal_health().error == 0, camera.focal_health()

"""DATE FOLDERS: each camera day starts the next numbered DCIM folder."""
from io import BytesIO
from PIL import Image
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.sd_presentation import show_sd_card, hide_sd_card
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.framing.outcomes import image_size, select_choice
from tools.walkthroughs.framing.size import choose_size

ITEM = 'date_folders_item'
LABELS = ('ON', 'OFF')
EXIF = 0x8769
DATE_TIME_ORIGINAL = 0x9003


def _earlier_photo():
    out = BytesIO()
    Image.new('RGB', (160, 120), (90, 120, 150)).save(out, 'JPEG')
    return out.getvalue()


EARLIER = {'DCIM/100_FUJI/DSCF0001.JPG': _earlier_photo()}


def _suffix(camera, photo):
    """_MMDD from the stock EXIF capture date of this exact card JPEG."""
    with Image.open(BytesIO(camera.card_file(photo['path']))) as image:
        stamp = image.getexif().get_ifd(EXIF)[DATE_TIME_ORIGINAL]
    return '_' + stamp[5:7] + stamp[8:10]


def _choose(camera, guide, index):
    hide_sd_card(guide)
    item = ref(menu=ITEM)
    with guide.step(t'Choose {item.path()}'):
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(f'Choose {LABELS[index]}'):
        select_choice(camera, index)
    # S1 accepts the staged native choice and returns directly to shooting.
    camera.half_press_shutter()
    camera.return_to_shooting()
    assert camera.word('save_data_date_folders') == (index == 0)


def _shoot(camera, guide, text):
    with guide.step(text):
        photo = camera.take_photo()
        show_sd_card(camera, guide, photo=photo)
        return photo


def _review(camera, guide, photo):
    with guide.step('Press playback to view the photo'):
        assert camera.enter_playback(photo)['path'] == photo['path']
    with guide.step('Press DISP/BACK to show photo information'):
        assert camera.show_photo_information()['path'] == photo['path']
    camera.half_press_shutter()
    camera.return_to_shooting()


def _reinsert_card(camera, guide):
    with guide.fixture('Turn off the camera, reinsert the card and turn it on'):
        camera.power_cycle(reinsert_sd_card=True)
        camera.wait_until(lambda: camera.word('save_data_date_folders') == 1,
                          'native settings reload after power-on')
        assert image_size(camera) == 2
    camera.return_to_shooting()


@still_capture_inputs
@card_files(EARLIER)
@walkthrough('Save each day in its own folder', role='hero', feature='date_folders', hero=ref(menu=ITEM))
def daily_folders(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose_size(camera, guide, 2)
    _choose(camera, guide, 0)

    def verify_on(camera, guide):
        camera.return_to_shooting()
        first = _shoot(camera, guide, 'Take the first photo of the day')
        folder = 'C:/DCIM/101' + _suffix(camera, first)
        assert first['path'] == folder + '/DSCF1001.JPG', first['path']
        _review(camera, guide, first)
        second = _shoot(camera, guide, 'Take another photo')
        assert second['path'] == folder + '/DSCF1002.JPG', second['path']
    camera.verify_option(ITEM, 0, verify_on)
    _disable(camera, guide)


def _disable(camera, guide):
    _choose(camera, guide, 1)

    def verify_off(camera, guide):
        camera.return_to_shooting()
        photo = _shoot(camera, guide, 'Take a photo with DATE FOLDERS off')
        folder = photo['path'].rsplit('/', 1)[0]
        assert not folder.endswith(_suffix(camera, photo)), photo['path']
        _review(camera, guide, photo)

    camera.verify_option(ITEM, 1, verify_off)


@still_capture_inputs
@card_files(EARLIER)
@walkthrough('Continue in the same folder after reinserting the card')
def card_reinsertion(camera, guide):
    camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    choose_size(camera, guide, 2)
    _choose(camera, guide, 0)
    first = _shoot(camera, guide, 'Take a photo before reinserting the card')
    folder = 'C:/DCIM/101' + _suffix(camera, first)
    assert first['path'] == folder + '/DSCF1001.JPG', first['path']
    _reinsert_card(camera, guide)
    second = _shoot(camera, guide, 'Shoot again after reinserting the card')
    assert second['path'] == folder + '/DSCF1002.JPG', second['path']
    _review(camera, guide, second)

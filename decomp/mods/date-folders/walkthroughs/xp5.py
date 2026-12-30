"""DATE FOLDERS on X-Processor 5: a numbered folder for each day, and never a changed or a second file.

After every picture the whole SD card is compared: each older file is there with the same bytes, and no folder number
has two folders. The days change by the camera's own clock, set with DATE/TIME."""
import hashlib
import json
from io import BytesIO

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardBusy, CardFiles
from tools.walkthroughs import saved_settings
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import card_files, still_capture_inputs
from tools.walkthroughs.stock.capture import prepare
from tools.walkthroughs.xe5_choices import CaptureChoices, _press, _read

OPTIONS = 'OFF', 'ON'
ROWS_END = 0x7ffffffe                                   # the key after a node's last row
HOUR, MINUTE = 3, 4                                     # fields of DATE/TIME after the date
SHOOTING_SETTING = 3                                    # its tab
QUIET_SECONDS = 3


def older_photo(shade):
    data = BytesIO()
    Image.new('RGB', (160, 120), (shade, 120, 150)).save(data, 'JPEG')
    return data.getvalue()


class SdCard:
    """The files in DCIM. check() compares every older file and answers the new ones."""

    def __init__(self, camera):
        self.camera = camera
        self.known = self._files()
        self._numbers(self.known)

    def _files(self):
        files = {}

        def walk(sd_card, entries):
            for entry in entries:
                if entry['kind'] == 'directory':
                    files.setdefault(entry['path'], None)
                    walk(sd_card, entry.get('children') or ())
                else:
                    files[entry['path']] = hashlib.sha256(sd_card.read(entry['path'])).hexdigest()

        def read():
            files.clear()
            sd_card = CardFiles.for_board(self.camera._card)
            try:
                walk(sd_card, [entry for entry in json.loads(sd_card.medium().tree())
                               if entry['name'].upper() == 'DCIM'])
            except CardBusy:
                return False
            return True
        self.camera.wait_until(read, 'the SD card at rest', seconds=20, instruction_limit=1 << 62)
        return files

    @staticmethod
    def _numbers(files):
        folders = [path.split('/')[2] for path, digest in files.items() if digest is None and path.count('/') == 2]
        numbers = [name[:3] for name in folders]
        assert len(numbers) == len(set(numbers)), f'two folders with one number: {folders}'

    def check(self, *expected):
        """expected: the new files as 'folder/name', in any order."""
        files = self._files()
        changed = [path for path, digest in self.known.items() if files.get(path, '') != digest]
        assert not changed, f'older files changed or gone: {changed}'
        new = sorted(path.removeprefix('/DCIM/') for path, digest in files.items() if digest and path not in self.known)
        assert new == sorted(expected), (new, expected)
        self._numbers(files)
        self.known = files


class Camera:
    def __init__(self, camera, guide):
        self.camera, self.guide = camera, guide
        self.menu = CaptureChoices(camera, guide)
        self.menu_in_set_up = False
        prepare(camera, guide)
        self.sd_card = SdCard(camera)

    def _open_menu(self):
        _press(self.camera, 'menu_ok_button')
        self.camera.wait_until(lambda: _read(self.camera, self.menu.menu_active) and self.menu._active(),
                               'the menu to open')

    def _back_to_shooting_setting(self):
        """Stock opens the menu on the page entered last, and CaptureChoices starts from a page below the tabs."""
        menu = self.menu
        self._open_menu()
        menu._enter('focus_stick.left')
        menu._enter('focus_stick.left')
        while menu._row() > SHOOTING_SETTING:           # each tab draws its page before it takes the next key
            self._keys('up', 1)
        assert menu._row() == SHOOTING_SETTING
        menu._enter()
        self.camera.return_to_shooting()
        self.menu_in_set_up = False

    def choose(self, option):
        if self.menu_in_set_up:
            self._back_to_shooting_setting()
        self.menu.open('MOD SETTINGS')
        self.menu.choose(self.menu.first_row('date-folders'), 'DATE FOLDERS', OPTIONS, OPTIONS.index(option))
        self.camera.return_to_shooting()

        def saved():
            document = saved_settings.saved(self.camera)
            # OFF is the default, which the file leaves out.
            return (isinstance(document, dict)
                    and document.get('save_data', {}).get('date_folders', False) == (option == 'ON'))
        self.camera.wait_until(saved, f'DATE FOLDERS {option} saved on the SD card', seconds=12)

    def now(self):
        """(year, month, day, hour, minute, second) of stock's clock."""
        return tuple(self.camera.board.read_memory(int(self.menu.target['clock_fields'], 0), 6))

    def rows(self):
        rows, keys = _read(self.camera, self.menu._active() + 0x20, 8), []
        while (key := _read(self.camera, rows + len(keys) * 16)) != ROWS_END and len(keys) < 64:
            keys.append(key)
        return keys

    def day(self):
        return '_%02d%02d' % self.now()[1:3]

    def set_before_midnight(self):
        """SET UP > USER SETTING > DATE/TIME to 23:59 of the same day."""
        camera, menu = self.camera, self.menu
        *path, row = menu.target['menu_date_time_path']
        camera.return_to_shooting()
        with self.guide.step('Choose SET UP > USER SETTING > DATE/TIME'):
            self._open_menu()
            for _ in range(3):
                if path[0] in self.rows():
                    break
                menu._enter('focus_stick.left')
            for key in path:
                rows = self.rows()
                menu._move(rows.index(key), count=len(rows))
                menu._enter()
            rows = self.rows()
            menu._move(rows.index(row), count=len(rows))
            menu._settle()
            _press(camera, 'menu_ok_button')
            menu._settle()
        day, hour, minute = self.now()[2:5]
        with self.guide.step('Set the clock to 23:59'):
            self._keys('right', HOUR + 1)
            self._keys('up', 23 - hour)
            self._keys('right', 1)
            self._keys('down', (minute - 59) % 60)
            # The clock keeps its seconds: the minute has to last for what follows.
            camera.wait_until(lambda: self.now()[5] < 5, 'a new minute', seconds=70, instruction_limit=1 << 62)
            _press(camera, 'menu_ok_button')
            menu._settle()
        self.menu_in_set_up = True
        camera.return_to_shooting()
        assert self.now()[2:5] == (day, 23, 59), self.now()

    def _keys(self, key, count):
        for _ in range(count):
            _press(self.camera, f'focus_stick.{key}')
            self.menu._settle()

    def wait_for_second(self, second):
        self.camera.wait_until(lambda: self.now()[5] >= second or self.now()[3] == 0, f'{second} s past the minute',
                               seconds=70, instruction_limit=1 << 62)
        assert self.now()[3:5] == (23, 59), self.now()

    def wait_for_midnight(self):
        self.camera.wait_until(lambda: self.now()[3] == 0, 'midnight', seconds=70, instruction_limit=1 << 62)

    def refused(self, title):
        """A full press that saves nothing."""
        camera = self.camera
        with self.guide.step(title):
            camera._shutter(True, False)
            camera._run_for(.3)
            camera._shutter(True, True)
            camera._run_for(.3)
            camera._shutter(False, False)
            camera._run_for(QUIET_SECONDS)
        self.sd_card.check()

    def shot(self, title, *names):
        with self.guide.step(title):
            self.camera.take_photo()
        self.sd_card.check(*names)

    def burst(self, title, first, count):
        """A burst that has to stay in one folder: first is 'folder/file number'."""
        with self.guide.step(title):
            photos = self.camera.take_photo(expected_count=count, hold_frames=count)['photos']
        folder, number = first.split('/')
        names = [f'{folder}/DSCF{int(number) + index:04}.JPG' for index in range(len(photos))]
        self.sd_card.check(*names)
        return names


def taken(camera, name):
    """The day in a photo's own data."""
    with Image.open(BytesIO(camera.card_file('C:/DCIM/' + name))) as image:
        stamp = image.getexif().get_ifd(0x8769)[0x9003]
    return '_' + stamp[5:7] + stamp[8:10]


def day_after(day):
    return f'_{day[1:3]}{int(day[3:]) + 1:02}'          # the guides start in the middle of a month


@needs_built('lib-picture-naming/xp5')
@still_capture_inputs
@card_files({'DCIM/100_FUJI/DSCF0001.JPG': older_photo(90)})
@walkthrough('Save each day in its own folder', role='test')
def xp5_day_change(camera, guide):
    """Singles and a burst around a midnight that comes while the camera is on."""
    it = Camera(camera, guide)
    it.shot('Take a photo with DATE FOLDERS off', '100_FUJI/DSCF0002.JPG')
    it.choose('ON')
    it.set_before_midnight()
    day, next_day = it.day(), day_after(it.day())
    it.shot('Take the first photo of the day', f'101{day}/DSCF0001.JPG')
    camera.select_drive('burst_high')
    it.wait_for_second(59)
    names = it.burst('Hold the shutter button over midnight', f'101{day}/0002', 8)
    assert taken(camera, names[0]) == day and taken(camera, names[-1]) == next_day, names
    it.burst('Take a burst on the new day', f'102{next_day}/0001', 2)
    camera.select_drive('single')
    it.choose('OFF')
    it.shot('Take a photo with DATE FOLDERS off again', '103_FUJI/DSCF0001.JPG')


@needs_built('lib-picture-naming/xp5')
@still_capture_inputs
@card_files({'DCIM/100_FUJI/DSCF0001.JPG': older_photo(90)})
@walkthrough('Save RAW and JPEG in the folder of the day', role='test')
def xp5_raw(camera, guide):
    def pair(name):
        return f'{name}.JPG', f'{name}.RAF'

    camera.set_fine_raw()                               # the helper needs the menu as it is after a start
    it = Camera(camera, guide)
    it.choose('ON')
    it.set_before_midnight()
    day, next_day = it.day(), day_after(it.day())
    it.shot('Take a photo', *pair(f'101{day}/DSCF0001'))
    it.wait_for_midnight()
    it.shot('Take a photo on the next day', *pair(f'102{next_day}/DSCF0001'))
    it.shot('Take a second photo', *pair(f'102{next_day}/DSCF0002'))


@needs_built('lib-picture-naming/xp5')
@still_capture_inputs
@card_files({'DCIM/998_1012/DSCF9998.JPG': older_photo(90)})
@walkthrough('Go on in folder 999', role='test')
def xp5_last_folder(camera, guide):
    it = Camera(camera, guide)
    assert it.day() == '_1012', it.now()                # the day the emulated camera starts with
    it.choose('ON')
    camera.select_drive('burst_high')
    with guide.step('Take a burst past file 9999'):
        photos = camera.take_photo(expected_count=3, hold_frames=3)['photos']
    it.sd_card.check('998_1012/DSCF9999.JPG', *(f'999_1012/DSCF{index:04}.JPG' for index in range(1, len(photos))))
    last = len(photos) - 1
    camera.select_drive('single')
    it.set_before_midnight()
    it.wait_for_midnight()
    it.shot('Take a photo on the next day', f'999_1012/DSCF{last + 1:04}.JPG')
    it.choose('OFF')
    it.shot('Take a photo with DATE FOLDERS off', f'999_1012/DSCF{last + 2:04}.JPG')


@needs_built('lib-picture-naming/xp5')
@still_capture_inputs
@card_files({'DCIM/999_1012/DSCF9998.JPG': older_photo(90)})
@walkthrough('Refuse a photo when no number is left', role='test')
def xp5_full(camera, guide):
    it = Camera(camera, guide)
    it.choose('ON')
    it.shot('Take the last photo', '999_1012/DSCF9999.JPG')
    it.refused('Press the shutter button once more')


@needs_built('lib-picture-naming/xp5')
@still_capture_inputs
@walkthrough('Record a movie over midnight', role='test')
def xp5_movie(camera, guide):
    it = Camera(camera, guide)
    it.choose('ON')
    it.set_before_midnight()
    day, next_day = it.day(), day_after(it.day())
    it.shot('Take a photo', f'100{day}/DSCF0001.JPG')
    camera.select_capture_mode('movie')
    it.wait_for_second(57)
    with guide.step('Record a movie over midnight'):
        movie = camera.take_movie(seconds=4)            # the SD card reader takes files up to 64 MiB
    it.sd_card.check(f'100{day}/DSCF0002.MOV')
    assert it.day() == next_day, (movie, it.now())
    with guide.step('Record a movie on the new day'):
        camera.take_movie(seconds=2)
    it.sd_card.check(f'101{next_day}/DSCF0001.MOV')
    camera.select_capture_mode('still')
    it.shot('Take a photo on the new day', f'101{next_day}/DSCF0002.JPG')


@needs_built('lib-picture-naming/xp5')
@still_capture_inputs
@card_files({'DCIM/100_FUJI/DSCF0001.JPG': older_photo(90)})
@walkthrough('Take a photo after the mods are removed', role='test')
def xp5_removed(camera, guide):
    """TEARDOWN hands the characters of SELECT FOLDER back to stock."""
    it = Camera(camera, guide)
    it.choose('ON')
    it.shot('Take a photo', f'101{it.day()}/DSCF0001.JPG')
    with guide.fixture('Remove the mods from the running camera'):
        camera.trial.finish()
    it.shot('Take a photo without the mods', '102_FUJI/DSCF0001.JPG')

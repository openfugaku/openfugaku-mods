"""X-S10 3.11: SET UP > FUJIMOD SET-UP > BOOT SETUP in the Focal menu.

The start-up patch starts only a flash-loader SD card, not a full card (`--loader full`). So the guide
proves what its SD card allows:

- on the full card, AUTOMATIC is refused before any write: the page says so, the row reads MANUAL and the internal
  flash keeps every byte;
- on a flash-loader card, AUTOMATIC backs up internal storage to the SD card, then installs the patch. The guide looks
  at the whole internal flash after every executed slice: no byte changes before the backup has ended, and the file on
  the SD card is the flash as it was, with the last 64 KiB filled as its receipt says. MANUAL removes the patch and
  makes no backup. Then the SD card comes out in the middle of a second backup: the page says that the backup did not
  finish, and no byte of the flash changes. With a low battery (`boot_setup_low_battery`) AUTOMATIC makes the backup and
  is then refused, and no byte of the flash changes.

The guide reads the messages on the LCD, not only in the page's memory: DO NOT TURN OFF THE CAMERA is there when the first
byte of the flash changes, and in the slice before that one."""
import json
from contextlib import nullcontext
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav
from emulator.viewer.xt3_511.focalized_ui_menu import PAGE_BUSY
from tools.emulator.prepare.xp4_rom_start import is_flash_loader_card
from tools.sd_boot.autostart_gate_runs import CHARGE_LOW, backup_difference, backup_files, set_charge

shared = import_module('decomp.mods.sd-autostart.xe4.walkthroughs.menu')
REFUSED = ['THIS SD CARD CANNOT START BY ITSELF', 'NOTHING WAS CHANGED']
ERROR_CARD, STOCK = -16, 1
ROW = (100, 112, 500, 152)  # the BOOT SETUP row in the 720x480 frame: blank while the message is up
STATUS = 'BEFORE STOCK\r\nAFTER STOCK\r\nRESULT -16\r\nSD CARD CANNOT START BY ITSELF. NOTHING WAS CHANGED.\r\n'


BACKING_UP, INSTALLING = 'BACKING UP INTERNAL DATA', ['INSTALLING AUTOSTART', 'DO NOT TURN OFF THE CAMERA']
NO_BACKUP = ['THE BACKUP DID NOT FINISH', 'NOTHING WAS CHANGED']
LOW_BATTERY = ['CHARGE THE BATTERY FIRST', 'NOTHING WAS CHANGED']
LOW_STATUS = 'BEFORE STOCK\r\nAFTER STOCK\r\nRESULT -18\r\nCHARGE THE BATTERY FIRST. NOTHING WAS CHANGED.\r\n'
BATTERY_LOW = 4                    # stock's BATT_STS_LOW, the first state below half
ERROR_BATTERY, ERROR_BACKUP, BLOCKS, BLOCK0 = -18, -17, 512, 0x20000
BACKUP_RUNNING, BACKUP_DONE = (1, 2, 3, 6), 4   # enum FM_InternalBackupState
PHASE_REFUSED, PHASE_BACKUP = 4, 5  # enum SdAutostart_Phase
CARD_CONTACT = (10, 4)             # the SD slot's contact, low with an SD card in it (walkthrough.json, inputs.gpio)
# Parts of the message in the 720x480 frame. The refusal's first line is wider than INSTALLING AUTOSTART, and its second
# is narrower than DO NOT TURN OFF THE CAMERA and wider than the backup's percentage.
WIDE_FIRST, WIDE_SECOND, SECOND = (145, 200, 176, 232), (125, 248, 150, 282), (200, 248, 260, 282)
PARTS = (WIDE_FIRST, WIDE_SECOND, SECOND)
WARNING, REFUSAL = [False, True, True], [True, False, True]     # the parts with ink: a write's message, any refusal's
ON_LCD = 4_000_000_000             # more than the 5 s of a refusal, about 2.7 G
PERCENT = (300, 235, 420, 275)     # the message's second line in the 720x480 frame


class _Backup:
    """What each executed slice shows while a backup runs: the page's percentages, and the flash against `flash`."""

    def __init__(self, camera, flash):
        self.camera, self.flash = camera, flash
        self.lines, self.percents = [], []
        self.running = self.ended = self.changed_early = False

    def __call__(self):
        camera = self.camera
        current = nav.state(camera)
        if current.busy and current.busy_frames > 0:
            lines = [nav._text(current.busy_text[i]) for i in range(2)]
            if lines[0] == BACKING_UP:
                percent = int(lines[1].removesuffix('%'))
                if percent not in self.percents:
                    self.percents.append(percent)
                lines = [BACKING_UP]
            if not self.lines or self.lines[-1] != lines:
                self.lines.append(lines)
        if self.ended:
            return
        # An earlier backup leaves its state behind, so only an end after this one ran counts.
        job = nav.mod_int(camera, 'FM_InternalBackup_status')
        self.running |= job in BACKUP_RUNNING and nav.mod_int(camera, 'SdAutostart_phase') == PHASE_BACKUP
        self.ended = self.running and job == BACKUP_DONE
        self.changed_early |= bytes(camera.board.nor_medium()) != self.flash


def _ink(camera, box):
    return any(min(pixel) > 128 for pixel in camera.pixels(box))


def _parts(camera):
    return [_ink(camera, box) for box in PARTS]


class _FirstWrite:
    """The parts of the message on the LCD when the first byte of the flash changes, and in the slice before."""

    def __init__(self, camera):
        self.camera, self.flash, self.last, self.seen = camera, bytes(camera.board.nor_medium())[:BLOCK0], None, None
        assert _parts(camera) != WARNING, 'the page before the message looks like the message'

    def __call__(self):
        if self.seen is not None:
            return
        parts = _parts(self.camera)
        try:
            changed = bytes(self.camera.board.nor_medium())[:BLOCK0] != self.flash
        except RuntimeError:            # a flash command is running
            changed = True
        if changed:
            self.seen = [self.last, parts]
        self.last = parts

    def check(self):
        assert self.seen == [WARNING, WARNING], f'the LCD does not show the message at the first write: {self.seen}'


def _refused_on_lcd(camera):
    """The refusal is on the LCD while the installer still shows it: a picture that comes after its 5 s does not count."""
    def over():
        return nav.mod_int(camera, 'SdAutostart_phase') != PHASE_REFUSED

    camera.wait_until(lambda: _parts(camera) == REFUSAL or over(), 'the refusal on the LCD', instruction_limit=ON_LCD)
    assert not over(), 'the refusal was not on the LCD during its time'


def _blocks(camera):
    return int.from_bytes(camera.read(camera.mod_address('FM_InternalBackup_status') + 4, 4), 'little')


def _automatic(camera):
    """The picker's AUTOMATIC on the focused BOOT SETUP row, not yet applied."""
    assert nav.focused(camera) == ('BOOT SETUP', 'MANUAL'), nav.focused(camera)
    nav.open_picker(camera, 'BOOT SETUP')
    assert nav.picker_choices(camera) == ['MANUAL', 'AUTOMATIC']
    nav.move_choice(camera, 1)


def _apply(camera):
    camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description='AUTOMATIC to apply')


def _page_back(camera, value):
    camera.wait_until(lambda: nav.state(camera).busy == 0 and nav.mod_int(camera, 'SdAutostart_phase') == 0,
                      'the message to clear by itself', instruction_limit=3 * shared.INSTRUCTIONS)
    assert camera.page_kind() == 'rows' and nav.focused(camera) == ('BOOT SETUP', value), nav.focused(camera)


def _backup_first(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, shared.SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.goto_row(camera, 'BOOT SETUP')
    flash = bytes(camera.board.nor_medium())
    watch, first = _Backup(camera, flash), _FirstWrite(camera)
    _automatic(camera)
    with camera.probing(watch), camera.probing(first), guide.step(
            'Choose BOOT SETUP > AUTOMATIC with a flash-loader SD card',
            'The camera checks the SD card and copies internal storage to it, with a percentage. Only then it installs.'):
        _apply(camera)
        camera.wait_until(lambda: watch.percents and watch.percents[-1] >= 10, 'the backup to show 10%',
                          instruction_limit=2 * shared.INSTRUCTIONS)
        shown = camera.pixels(PERCENT)
        camera.wait_until(lambda: watch.percents[-1] >= 50, 'the backup to show 50%',
                          instruction_limit=2 * shared.INSTRUCTIONS)
        assert camera.pixels(PERCENT) != shown
        _page_back(camera, 'AUTOMATIC')
    first.check()
    assert watch.ended and not watch.changed_early, 'the flash changed before the backup had ended'
    assert watch.lines == [INSTALLING, [BACKING_UP], INSTALLING], watch.lines
    assert watch.percents == sorted(watch.percents) and len(watch.percents) > 20, watch.percents
    assert nav.mod_int(camera, 'SdAutostart_result') == 0
    assert nav.mod_int(camera, 'SdAutostart_after') == shared.PATCHED
    installed = bytes(camera.board.nor_medium())
    assert installed[:BLOCK0] != flash[:BLOCK0] and installed[BLOCK0:] == flash[BLOCK0:]
    with guide.step('The SD card holds BACKUP/XS10_001.IMG', 'It is internal storage as it was before the install.'):
        files = backup_files(camera.board)
        difference = backup_difference(files, flash, camera.target)
        assert difference is None, difference
    return files


def _without_backup(camera, guide, files, first=None):
    """MANUAL needs no backup; then an SD card taken out in the middle of one. `first`: the X-S10's look at the LCD, whose
    parts of the message are this body's."""
    with camera.probing(first) if first else nullcontext():
        shared._choose(camera, guide, 'MANUAL')
    if first:
        first.check()
    assert _blocks(camera) == BLOCKS and sorted(backup_files(camera.board)) == sorted(files)
    flash = bytes(camera.board.nor_medium())
    watch = _Backup(camera, flash)
    _automatic(camera)
    with camera.probing(watch):
        _apply(camera)
        camera.wait_until(lambda: watch.percents and watch.percents[-1] >= 20, 'the second backup to show 20%',
                          instruction_limit=2 * shared.INSTRUCTIONS)
        with guide.step('Take the SD card out during the backup',
                        'The camera says that the backup did not finish and that nothing was changed.'):
            camera.board.set_gpio_input(*CARD_CONTACT, True)
            camera.wait_until(lambda: watch.lines[-1] == NO_BACKUP, 'the refusal',
                              instruction_limit=6 * shared.INSTRUCTIONS)
            if first:
                _refused_on_lcd(camera)
        with guide.step('Wait a few seconds', 'The page comes back by itself and BOOT SETUP reads MANUAL.'):
            _page_back(camera, 'MANUAL')
    assert watch.running and not watch.ended, 'the second backup was to run and not to finish'
    assert not watch.changed_early and bytes(camera.board.nor_medium()) == flash, 'the flash changed without a backup'
    values = {name: nav.mod_int(camera, 'SdAutostart_' + name) for name in ('result', 'before', 'after', 'busy')}
    assert values == dict(result=ERROR_BACKUP, before=shared.UNINSTALLED, after=shared.UNINSTALLED, busy=0), values
    camera.board.set_gpio_input(*CARD_CONTACT, False)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _file(camera, path):
    """The SD card file's bytes, empty while the firmware has not written it."""
    try:
        return camera.card_file(path)
    except Exception:
        return b''


def _section(camera):
    text = _file(camera, 'FUJIMOD/SETTINGS.JSN')
    try:
        return json.loads(text).get('sd_autostart', {})    # an empty section is left out of the file
    except ValueError:
        return None                             # absent, or being written


def _refusal(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, shared.SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.goto_row(camera, 'BOOT SETUP')
    assert nav.focused(camera) == ('BOOT SETUP', 'MANUAL'), nav.focused(camera)
    flash, runs = bytes(camera.board.nor_medium()), nav.mod_int(camera, 'SdAutostart_runs')
    nav.open_picker(camera, 'BOOT SETUP')
    assert nav.picker_choices(camera) == ['MANUAL', 'AUTOMATIC']
    nav.move_choice(camera, 1)

    def shown():
        current = nav.state(camera)
        return (current.busy and current.busy_frames > 0 and camera.page_kind() == PAGE_BUSY
                and [nav._text(current.busy_text[i]) for i in range(2)] == REFUSED)

    with guide.step('Choose BOOT SETUP > AUTOMATIC with the full SD card',
                    'The camera says that this SD card cannot start by itself and that nothing was changed.'):
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description='AUTOMATIC to apply')
        camera.wait_until(shown, 'the refusal', instruction_limit=shared.INSTRUCTIONS)
        _refused_on_lcd(camera)
    message = camera.pixels(ROW)
    with guide.step('Wait a few seconds', 'The page comes back by itself and BOOT SETUP reads MANUAL.'):
        camera.wait_until(lambda: nav.state(camera).busy == 0 and nav.mod_int(camera, 'SdAutostart_phase') == 0,
                          'the message to clear by itself', instruction_limit=2 * shared.INSTRUCTIONS)
        camera.wait_until(lambda: camera.pixels(ROW) != message, 'the row on the screen again',
                          instruction_limit=shared.INSTRUCTIONS)
        assert camera.page_kind() == 'rows'
        assert nav.focused(camera) == ('BOOT SETUP', 'MANUAL'), nav.focused(camera)
    values = {name: nav.mod_int(camera, 'SdAutostart_' + name)
              for name in ('runs', 'result', 'before', 'after', 'busy', 'installedState')}
    assert values == dict(runs=runs + 1, result=ERROR_CARD, before=STOCK, after=STOCK, busy=0, installedState=0), values
    assert bytes(camera.board.nor_medium()) == flash
    camera.wait_until(lambda: _file(camera, 'FUJIMOD/AUTOSTRT.TXT') == STATUS.encode(), 'the status file',
                      instruction_limit=shared.INSTRUCTIONS)
    camera.wait_until(lambda: _section(camera) == {}, 'the setting to go back', instruction_limit=shared.INSTRUCTIONS)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('BOOT SETUP on the X-S10: AUTOMATIC with an SD card that can and one that cannot start', role='test')
def boot_setup(camera, guide):
    if is_flash_loader_card(camera.card.card):
        files = _backup_first(camera, guide)
        _without_backup(camera, guide, files, _FirstWrite(camera))
    else:
        _refusal(camera, guide)


@walkthrough('BOOT SETUP on the X-S10: AUTOMATIC with a low battery changes nothing', role='test')
def boot_setup_low_battery(camera, guide):
    """The battery is asked right before the first write, after the whole backup. A guide of its own: stock's battery
    state does not rise again while the camera is on, so nothing could be installed or removed after it."""
    if not is_flash_loader_card(camera.card.card):
        _refusal(camera, guide)         # a full card is refused first, whatever the battery holds
        return
    set_charge(camera.board, CHARGE_LOW, camera.catalog.firmware_id)
    camera.wait_until(lambda: camera.read(int(camera.target['symbols']['battery_level'], 0), 1)[0] == BATTERY_LOW,
                      "stock's battery state to read LOW", instruction_limit=shared.INSTRUCTIONS)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, shared.SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.goto_row(camera, 'BOOT SETUP')
    flash = bytes(camera.board.nor_medium())
    watch = _Backup(camera, flash)
    _automatic(camera)
    with camera.probing(watch), guide.step(
            'Choose BOOT SETUP > AUTOMATIC with a battery that shows one bar',
            'The camera backs up internal storage, then asks for a charged battery and says that nothing was changed.'):
        _apply(camera)
        camera.wait_until(lambda: watch.lines and watch.lines[-1] == LOW_BATTERY, 'the refusal',
                          instruction_limit=6 * shared.INSTRUCTIONS)
        _refused_on_lcd(camera)
        assert watch.lines[-1] == LOW_BATTERY
    message = camera.pixels(ROW)
    with guide.step('Wait a few seconds', 'The page comes back by itself and BOOT SETUP reads MANUAL.'):
        _page_back(camera, 'MANUAL')
        camera.wait_until(lambda: camera.pixels(ROW) != message, 'the row on the screen again',
                          instruction_limit=shared.INSTRUCTIONS)
    assert watch.ended and not watch.changed_early
    values = {name: nav.mod_int(camera, 'SdAutostart_' + name)
              for name in ('result', 'before', 'after', 'busy', 'installedState')}
    assert values == dict(result=ERROR_BATTERY, before=STOCK, after=STOCK, busy=0, installedState=0), values
    assert bytes(camera.board.nor_medium()) == flash, 'the flash changed with a low battery'
    camera.wait_until(lambda: _file(camera, 'FUJIMOD/AUTOSTRT.TXT') == LOW_STATUS.encode(), 'the status file',
                      instruction_limit=shared.INSTRUCTIONS)
    camera.wait_until(lambda: _section(camera) == {}, 'the setting to go back', instruction_limit=shared.INSTRUCTIONS)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0

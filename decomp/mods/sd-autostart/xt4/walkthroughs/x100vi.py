"""X-T4 2.12: SET UP > FUJIMOD SET-UP > BOOT SETUP in the menu look the camera opens in: AUTOMATIC installs the SD
autostart patch, MANUAL removes it.

The steps and checks are the STOCK look's guide's (menu.py). In this look the page is the shared FUJIMOD SET-UP
(focalized-ui/xt3_fujimod_setup.c) and the message is a notice over it that no key puts away while the change runs. The
guide reads the notice as the menu publishes it, after every executed slice."""
from importlib import import_module

from fujimod.walkthroughs import ref, walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from tools.focalized_ui.observation import DIALOG_NOTICE
from tools.sd_boot.autostart_gate_runs import backup_difference, backup_files
from tools.walkthroughs.fixtures import card_files

stock = import_module('decomp.mods.sd-autostart.xt4.walkthroughs.menu')
backup = stock.backup
ROW = 'BOOT SETUP'
CHOICES = ('MANUAL', 'AUTOMATIC')
WARNING = 'DO NOT TURN OFF THE CAMERA'
INSTALLED_STATE = {'MANUAL': stock.UNINSTALLED, 'AUTOMATIC': stock.PATCHED}  # SdAutostart_after


def _value(camera, name):
    """A signed int of the installer or of the backup library."""
    return int.from_bytes(camera.read(camera.mod_address(name), 4), 'little', signed=True)


def _notice(camera):
    """The two lines of the notice over the page, or None."""
    seen = nav.observed(camera)
    if seen.sequence & 1 or seen.modal_dialog != DIALOG_NOTICE:  # an odd sequence: being published
        return None
    assert nav.text(seen.modal_title) == ROW, nav.text(seen.modal_title)
    return bytes(seen.modal_text.utf8).split(b'\0')[0].decode('ascii').split('\n')


class _Watch:
    """What each executed slice shows while a change runs: the notice's lines, a backup's percentages, and the flash
    against `flash` until a backup has ended. The installer can run while MENU/OK is still held, so a probe of the
    press and of the waits after it reads them."""

    def __init__(self, camera, flash=None):
        self.camera, self.flash = camera, flash
        self.lines, self.percents, self.first = [], [], None
        self.running = self.ended = self.changed_early = False

    def __call__(self):
        camera = self.camera
        lines = _notice(camera)
        if lines is not None:
            if self.first is None:
                self.first = dict(busy=_value(camera, 'SdAutostart_busy'), after=_value(camera, 'SdAutostart_after'))
            if lines[0] == backup.BACKING_UP:
                percent = int(lines[1].removesuffix('%'))
                if percent not in self.percents:
                    self.percents.append(percent)
                lines = [backup.BACKING_UP]
            if not self.lines or self.lines[-1] != lines:
                self.lines.append(lines)
        if self.flash is None or self.ended:
            return
        # An earlier backup leaves its state behind, so only an end after this one ran counts.
        job = _value(camera, 'FM_InternalBackup_status')
        self.running |= job in backup.BACKUP_RUNNING and _value(camera, 'SdAutostart_phase') == backup.PHASE_BACKUP
        self.ended = self.running and job == backup.BACKUP_DONE
        self.changed_early |= bytes(camera.board.nor_medium()) != self.flash


def _shown(camera):
    """The choice the BOOT SETUP row stands on, or None. FUJIMOD SET-UP lays its rows out itself, and the menu then
    publishes the focused row's name alone: the state is the installer's, and _list finds the row's list on it."""
    state = _value(camera, 'SdAutostart_installedState')
    named = nav.text(nav.observed(camera).focused_label) == ROW
    return CHOICES[state] if named and state in range(len(CHOICES)) else None


def _boot_setup(camera):
    """Open the page on the BOOT SETUP row; returns the choice it stands on."""
    nav.MenuNodes(camera).select(ref(menu='xt3_boot_setup'))
    camera.wait_until(lambda: _shown(camera) is not None, f'the value of {ROW}', instruction_limit=nav.FRAME_LIMIT)
    return _shown(camera)


def _press(camera, target):
    """MENU/OK on `target` in the open list. The notice may already be up, so nothing here waits for a still screen."""
    applied = nav.observed(camera).applied_count
    camera.press('menu_ok', until=lambda: nav.observed(camera).picker == 0
                 and nav.observed(camera).applied_count != applied, description=f'{target} to apply',
                 instruction_limit=nav.FRAME_LIMIT)
    seen = nav.observed(camera)
    assert (seen.applied_count, seen.applied_key) == (applied + 1, CHOICES.index(target)), (
        applied, seen.applied_count, seen.applied_key)


def _list(camera, target):
    """The row's list, on `target`, not yet applied."""
    opened = nav.open_picker(camera, ROW)
    assert (opened.option_count, opened.option_index) == (len(CHOICES), 1 - CHOICES.index(target)), (
        opened.option_count, opened.option_index)
    nav.to_option(camera, CHOICES.index(target))
    assert nav.text(nav.observed(camera).option_label) == target, nav.text(nav.observed(camera).option_label)
    assert _notice(camera) is None, _notice(camera)


def _page_back(camera, target, limit):
    """The notice goes by itself, and the row shows `target`."""
    camera.wait_until(lambda: nav.observed(camera).modal_dialog == 0 and _value(camera, 'SdAutostart_phase') == 0,
                      f'the {target} message to clear by itself', instruction_limit=limit)
    nav.settled(camera, 'the page after the message')
    assert nav.tree_up(camera) and _shown(camera) == target, (
        nav.text(nav.observed(camera).focused_label), _shown(camera))


def _choose(camera, guide, target):
    """Apply `target` on BOOT SETUP, watch its message come and go, then close the menu and find the outcome on the SD
    card: the settings are saved on the shooting screen."""
    shown = _boot_setup(camera)
    assert shown in CHOICES and shown != target, shown
    runs, install, done = _value(camera, 'SdAutostart_runs'), target == 'AUTOMATIC', INSTALLED_STATE[target]
    _list(camera, target)
    flash = bytes(camera.board.nor_medium())
    watch = _Watch(camera, flash if install else None)
    expected = ['INSTALLING AUTOSTART' if install else 'REMOVING AUTOSTART', WARNING]
    with camera.probing(watch):
        _press(camera, target)
        camera.wait_until(lambda: watch.first is not None, f'the {target} message',
                          instruction_limit=stock.INSTRUCTIONS)
        assert watch.lines[0] == expected, watch.lines
        assert watch.first['busy'] == 1 and watch.first['after'] != done, watch.first
        _page_back(camera, target, stock.BACKUP_INSTRUCTIONS if install else stock.INSTRUCTIONS)
    assert (_value(camera, 'SdAutostart_after'), _value(camera, 'SdAutostart_runs')) == (done, runs + 1)
    if install:
        assert watch.ended and not watch.changed_early, 'the flash changed before the backup had ended'
        assert watch.lines == [expected, [backup.BACKING_UP], expected], watch.lines
        assert watch.percents == sorted(watch.percents) and len(watch.percents) > 20, watch.percents
        difference = backup_difference(backup_files(camera.board), flash, camera.target)
        assert difference is None, difference
    else:
        assert watch.lines == [expected], watch.lines
    assert _value(camera, 'SdAutostart_result') == 0 and _value(camera, 'SdAutostart_busy') == 0
    assert _value(camera, 'SdAutostart_installedState') == CHOICES.index(target)
    with guide.step(f'Choose {ROW} > {target}',
                    f'{expected[0]} stays up until the camera is done, then the row shows {target}.'):
        pass
    nav.close_menu(camera)
    camera.wait_until(lambda: stock._on_card(camera, target), f'AUTOSTRT.TXT and SETTINGS.JSN after {target}',
                      instruction_limit=stock.INSTRUCTIONS)


def _card_out(camera, guide, files):
    """AUTOMATIC with the SD card taken out in the middle of its backup: no byte of the flash changes."""
    assert backup._blocks(camera) == backup.BLOCKS and sorted(backup_files(camera.board)) == sorted(files)
    assert _boot_setup(camera) == 'MANUAL'
    _list(camera, 'AUTOMATIC')
    flash = bytes(camera.board.nor_medium())
    watch = _Watch(camera, flash)
    with camera.probing(watch):
        _press(camera, 'AUTOMATIC')
        camera.wait_until(lambda: watch.percents and watch.percents[-1] >= 20, 'the second backup to show 20%',
                          instruction_limit=2 * stock.INSTRUCTIONS)
        with guide.step('Take the SD card out during the backup',
                        'The camera says that the backup did not finish and that nothing was changed.'):
            camera.board.set_gpio_input(*backup.CARD_CONTACT, True)
            camera.wait_until(lambda: watch.lines[-1] == backup.NO_BACKUP, 'the refusal',
                              instruction_limit=6 * stock.INSTRUCTIONS)
        with guide.step('Wait a few seconds', f'The page comes back by itself and {ROW} reads MANUAL.'):
            _page_back(camera, 'MANUAL', 3 * stock.INSTRUCTIONS)
    assert watch.running and not watch.ended, 'the second backup was to run and not to finish'
    assert not watch.changed_early and bytes(camera.board.nor_medium()) == flash, 'the flash changed without a backup'
    values = {name: _value(camera, 'SdAutostart_' + name) for name in ('result', 'before', 'after', 'busy')}
    assert values == dict(result=backup.ERROR_BACKUP, before=stock.UNINSTALLED, after=stock.UNINSTALLED, busy=0), values
    camera.board.set_gpio_input(*backup.CARD_CONTACT, False)
    nav.close_menu(camera)
    assert camera.focal_health().error == 0


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Remove SD autostart from BOOT SETUP on the X-T4', role='test')
def removal(camera, guide):
    """The release's smoke guide: its image boots with autostart installed. `boot_setup` installs it too, which reads
    the whole ffboot.bin and backs up the 64 MiB of internal storage: over an hour in the emulator."""
    assert _boot_setup(camera) == 'AUTOMATIC'
    nav.close_menu(camera)
    _choose(camera, guide, 'MANUAL')
    assert camera.focal_health().error == 0


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Install and remove SD autostart from BOOT SETUP on the X-T4', role='test')
def boot_setup(camera, guide):
    original = _boot_setup(camera)
    nav.close_menu(camera)
    if original == 'AUTOMATIC':
        _choose(camera, guide, 'MANUAL')
    _choose(camera, guide, 'AUTOMATIC')
    files = backup_files(camera.board)
    # MANUAL makes no backup; then an SD card taken out during a second one.
    _choose(camera, guide, 'MANUAL')
    _card_out(camera, guide, files)

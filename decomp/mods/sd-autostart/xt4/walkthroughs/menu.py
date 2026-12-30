"""X-T4 2.12: SET UP > FUJIMOD SET-UP > BOOT SETUP in the Focal menu: AUTOMATIC installs the SD autostart patch, MANUAL
removes it. Each change shows its message, INSTALLING or REMOVING AUTOSTART over DO NOT TURN OFF THE CAMERA,
that the page clears by itself once the flash work is done.

AUTOMATIC first backs up internal storage to the SD card, with its own message and a percentage. The guide looks at the
whole internal flash after every executed slice: no byte changes before the backup has ended, and the file on the SD
card is the flash as it was. MANUAL makes no backup. At the end the SD card comes out in the middle of a second backup:
the page says that the backup did not finish, and no byte of the flash changes. These parts are the X-S10 guide's.

Each value is applied in its own menu visit: lib/settings saves only on the shooting screen. After the page closes, the
SD card holds the outcome in the status file FUJIMOD/AUTOSTRT.TXT and the sd_autostart entry of
FUJIMOD/SETTINGS.JSN."""
from contextlib import nullcontext
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav
from emulator.viewer.xt3_511.focalized_ui_menu import PAGE_BUSY
from tools.sd_boot.autostart_gate_runs import backup_difference, backup_files
from tools.walkthroughs import saved_settings

backup = import_module('decomp.mods.sd-autostart.xs10.walkthroughs.menu')
SET_UP = 'SET UP'
PATCHED, UNINSTALLED = 2, 3  # SdAutostart_after
INSTRUCTIONS = 12_000_000_000  # AUTOMATIC first reads the whole ffboot.bin to check the SD card
BACKUP_INSTRUCTIONS = 6 * INSTRUCTIONS  # and then backs up the 64 MiB of internal storage


class _Busy:
    """The first busy page sampled after the apply, with the installer's state at that same slice.

    The installer can start, write and finish while MENU/OK is still held: the press path holds the
    key until the scanner samples it, and on an idle body the timer ticks run the whole flash work inside that
    hold. A wait after the press then only finds the page back on its rows. The probe runs after every executed
    slice of the press (`XT3Camera.probing`), so the message is seen while it is up, whenever that is."""

    def __init__(self, camera):
        self.camera, self.seen = camera, None

    def __call__(self):
        camera = self.camera
        if self.seen is not None:
            return
        current = nav.state(camera)
        if not (current.busy and current.busy_frames > 0 and camera.page_kind() == PAGE_BUSY):
            return
        self.seen = dict(text=[nav._text(current.busy_text[i]) for i in range(2)],
                         busy=nav.mod_int(camera, 'SdAutostart_busy'),
                         after=nav.mod_int(camera, 'SdAutostart_after'),
                         instructions=camera.board.instructions)


def _boot_setup(camera):
    """Open the page on the BOOT SETUP row; returns the value it shows."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.goto_row(camera, 'BOOT SETUP')
    return nav.focused(camera)[1]


def _on_card(camera, target):
    """The SD card holds `target`'s outcome in the status file and in the saved settings."""
    status = saved_settings.read(camera, 'FUJIMOD/AUTOSTRT.TXT')
    outcome = f'AFTER {"INSTALLED" if target == "AUTOMATIC" else "REMOVED"}\r\nRESULT 0\r\n'
    return bool(status) and status.endswith(outcome.encode('ascii')) \
        and saved_settings.section(camera, 'sd_autostart', {}) == ({} if target == 'AUTOMATIC' else {'enabled': False})


def _choose(camera, guide, target):
    """Apply `target` (MANUAL or AUTOMATIC) on BOOT SETUP, watch its message come and go, then close the page and
    find the outcome on the SD card."""
    shown = _boot_setup(camera)
    assert shown != target, shown
    runs = nav.mod_int(camera, 'SdAutostart_runs')
    nav.open_picker(camera, 'BOOT SETUP')
    assert nav.picker_choices(camera) == ['MANUAL', 'AUTOMATIC']
    nav.move_choice(camera, 1 if target == 'AUTOMATIC' else 0)
    count, refused = nav.state(camera).apply_count, nav.state(camera).apply_refused
    assert not nav.state(camera).busy
    install, flash = target == 'AUTOMATIC', bytes(camera.board.nor_medium())
    busy, watch = _Busy(camera), backup._Backup(camera, flash)
    with camera.probing(busy), camera.probing(watch) if install else nullcontext():
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description=f'{target} to apply')
        assert nav.state(camera).apply_count == count + 1 and nav.state(camera).apply_refused == refused
        camera.wait_until(lambda: busy.seen is not None, f'the {target} message', instruction_limit=INSTRUCTIONS)
        expected = ['INSTALLING AUTOSTART' if install else 'REMOVING AUTOSTART', 'DO NOT TURN OFF THE CAMERA']
        assert busy.seen['text'] == expected, busy.seen
        assert busy.seen['busy'] == 1, busy.seen
        done = PATCHED if install else UNINSTALLED
        assert busy.seen['after'] != done, busy.seen
        camera.wait_until(lambda: nav.state(camera).busy == 0, f'the {target} message to clear by itself',
                          instruction_limit=BACKUP_INSTRUCTIONS if install else INSTRUCTIONS)
    camera.wait_until(lambda: nav.mod_int(camera, 'SdAutostart_after') == done
                      and nav.mod_int(camera, 'SdAutostart_runs') == runs + 1
                      and nav.mod_int(camera, 'SdAutostart_phase') == 0, f'the {target} work',
                      instruction_limit=INSTRUCTIONS)
    if install:
        assert watch.ended and not watch.changed_early, 'the flash changed before the backup had ended'
        assert watch.lines == [expected, [backup.BACKING_UP], expected], watch.lines
        assert watch.percents == sorted(watch.percents) and len(watch.percents) > 20, watch.percents
        difference = backup_difference(backup_files(camera.board), flash, camera.target)
        assert difference is None, difference
    assert nav.mod_int(camera, 'SdAutostart_result') == 0 and nav.mod_int(camera, 'SdAutostart_busy') == 0
    assert nav.mod_int(camera, 'SdAutostart_installedState') == (1 if target == 'AUTOMATIC' else 0)
    assert camera.page_kind() == 'rows' and nav.focused(camera) == ('BOOT SETUP', target), nav.focused(camera)
    with guide.step(f'Choose BOOT SETUP > {target}',
                    f'{expected[0]} stays up until the camera is done, then the row shows {target}.'):
        pass
    nav.leave_group(camera)
    nav.close_page(camera)
    camera.wait_until(lambda: _on_card(camera, target), f'AUTOSTRT.TXT and SETTINGS.JSN after {target}',
                      instruction_limit=INSTRUCTIONS)


@walkthrough('Install and remove SD autostart from BOOT SETUP on the X-T4', role='test')
def boot_setup(camera, guide):
    original = _boot_setup(camera)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert original in ('MANUAL', 'AUTOMATIC'), original
    if original == 'AUTOMATIC':
        _choose(camera, guide, 'MANUAL')
    _choose(camera, guide, 'AUTOMATIC')
    # MANUAL again, then an SD card taken out during a second backup.
    assert _boot_setup(camera) == 'AUTOMATIC'
    backup._without_backup(camera, guide, backup_files(camera.board))

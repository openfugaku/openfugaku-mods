"""X-E4 2.01: SET UP > FUJIMOD SET-UP > BOOT SETUP in the Focal menu: AUTOMATIC installs the SD autostart patch, MANUAL
removes it. Each change shows one message, INSTALLING or REMOVING AUTOSTART over DO NOT TURN OFF THE CAMERA,
that the page clears by itself once the flash work is done."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201 import focal_nav as nav
from emulator.viewer.xt3_511.focalized_ui_menu import PAGE_BUSY

SET_UP = 'SET UP'
PATCHED, UNINSTALLED = 2, 3  # SdAutostart_after
INSTRUCTIONS = 12_000_000_000  # AUTOMATIC first reads the whole ffboot.bin to check the SD card


class _Busy:
    """The first busy page sampled after the apply, with the installer's state at that same slice.

    On the X-E4 the installer can start, write and finish while MENU/OK is still held: the press path holds the
    key until the scanner samples it, and on this idle body the timer ticks run the whole flash work inside that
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


def _choose(camera, guide, target):
    """Apply `target` (MANUAL or AUTOMATIC) on the focused BOOT SETUP row and watch its message come and go."""
    runs = nav.mod_int(camera, 'SdAutostart_runs')
    nav.open_picker(camera, 'BOOT SETUP')
    assert nav.picker_choices(camera) == ['MANUAL', 'AUTOMATIC']
    nav.move_choice(camera, 1 if target == 'AUTOMATIC' else 0)
    count, refused = nav.state(camera).apply_count, nav.state(camera).apply_refused
    assert not nav.state(camera).busy
    busy = _Busy(camera)
    with camera.probing(busy):
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description=f'{target} to apply')
        assert nav.state(camera).apply_count == count + 1 and nav.state(camera).apply_refused == refused
        camera.wait_until(lambda: busy.seen is not None, f'the {target} message', instruction_limit=INSTRUCTIONS)
    expected = ['INSTALLING AUTOSTART' if target == 'AUTOMATIC' else 'REMOVING AUTOSTART', 'DO NOT TURN OFF THE CAMERA']
    assert busy.seen['text'] == expected, busy.seen
    assert busy.seen['busy'] == 1, busy.seen
    done = PATCHED if target == 'AUTOMATIC' else UNINSTALLED
    assert busy.seen['after'] != done, busy.seen
    camera.wait_until(lambda: nav.state(camera).busy == 0, f'the {target} message to clear by itself',
                      instruction_limit=INSTRUCTIONS)
    camera.wait_until(lambda: nav.mod_int(camera, 'SdAutostart_after') == done
                      and nav.mod_int(camera, 'SdAutostart_runs') == runs + 1
                      and nav.mod_int(camera, 'SdAutostart_phase') == 0, f'the {target} work',
                      instruction_limit=INSTRUCTIONS)
    assert nav.mod_int(camera, 'SdAutostart_result') == 0 and nav.mod_int(camera, 'SdAutostart_busy') == 0
    assert nav.mod_int(camera, 'SdAutostart_installedState') == (1 if target == 'AUTOMATIC' else 0)
    assert camera.page_kind() == 'rows' and nav.focused(camera) == ('BOOT SETUP', target), nav.focused(camera)
    with guide.step(f'Choose BOOT SETUP > {target}',
                    f'{expected[0]} stays up until the camera is done, then the row shows {target}.'):
        pass


@walkthrough('Install and remove SD autostart from BOOT SETUP on the X-E4', role='test')
def boot_setup(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.goto_row(camera, 'BOOT SETUP')
    original = nav.focused(camera)[1]
    assert original in ('MANUAL', 'AUTOMATIC'), original
    other = 'AUTOMATIC' if original == 'MANUAL' else 'MANUAL'
    _choose(camera, guide, other)
    _choose(camera, guide, original)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0

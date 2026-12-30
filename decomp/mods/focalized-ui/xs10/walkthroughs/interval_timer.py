"""X-S10 3.11: an interval timer run started from the Focal menu.

SHOOTING SETTING > INTERVAL TIMER SHOOTING (row key 0xb5) opens the table of UI_SETP_INTERVAL (0x3db): six columns of
numbers. Stock's own screens lead from the numbers to the run (stock boot, no mods, the same emulator, the still setup
at M, 2026-12-24):

- MENU/OK on the row opens INTERVAL/NUMBER OF TIMES on its hour. LEFT and RIGHT go between the columns, UP and DOWN
  store the next number at once. DOWN on 01 m with 00 s makes it 00 m 01 s, stock's shortest interval.
- MENU/OK (END) opens START WAITING TIME, 0 h 00 m; MENU/OK (START) closes the menu and starts the run.
- The run sets UI_SETP_INTERVAL_STATUS (0x3e4) and counts its pictures in UI_SETP_INTERVAL_COUNT (0x3e2). At its end
  both are 0 again; there were two photographs, and the six numbers stayed as chosen.
- DISP/BACK (CANCEL) in INTERVAL/NUMBER OF TIMES goes back to the list and puts back the numbers the screen opened
  with. In START WAITING TIME it goes back to the hour of the first screen and keeps them; a second DISP/BACK puts
  them back.

The Focal page had an editor of its own for the six numbers: MENU/OK there stored them and went back to the list, so no
run could be started. The setting is one of FOCAL_XT3_MENU_STOCK_LISTS and MENU/OK on the row opens stock's screen.

`interval_run` starts a run of two pictures and reads the run's own settings in the bank, the photographs on the SD
card and the Focal menu afterwards. `interval_leave` leaves both screens with DISP/BACK."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from .stock_handoff import leave_stock, stock_setting, stock_shows

SHOOTING = 'SHOOTING SETTING'
ROW = 'INTERVAL TIMER SHOOTING'
HOUR, MINUTE, SECOND, TIMES, START_HOUR, START_MINUTE = range(0x3dc, 0x3e2)     # UI_SETP_INTERVAL_HOUR and after
# Where stock's stored-settings getter (0x011316f0) reads each number in the live settings bank: offset and bytes.
BANK = 0x01b60504
NUMBERS = {HOUR: (0x3dc, 1), MINUTE: (0x3dd, 1), SECOND: (0x3de, 1), TIMES: (0x10e, 2), START_HOUR: (0x8d8c, 1),
           START_MINUTE: (0x8d8d, 1)}
STATUS, STATUS_BIT = 0x4, 0x20          # UI_SETP_INTERVAL_STATUS: set while a run is on
AS_FOUND = {HOUR: 0, MINUTE: 1, SECOND: 0, TIMES: 1, START_HOUR: 0, START_MINUTE: 0}
SHORTEST = {**AS_FOUND, MINUTE: 0, SECOND: 1, TIMES: 2}
MENU_CLOSES = 0.5                       # of camera time, after the run's flag
RUN_SECONDS = 30                        # of camera time, for a run of two pictures 1 s apart


def _numbers(camera):
    return {setting: int.from_bytes(camera.read(BANK + at, size), 'little')
            for setting, (at, size) in NUMBERS.items()}


def _running(camera):
    return bool(camera.read(BANK + STATUS, 1)[0] & STATUS_BIT)


def _photographs(camera):
    from tools.emulator.prepare.card import CardBusy, InvalidFile
    from tools.walkthroughs.photos import PhotoInventory
    try:
        return set(PhotoInventory(camera.board, camera.photo_store).poll(strict=True))
    except (CardBusy, InvalidFile):     # a file is being written
        return set()


def _to_row(camera):
    nav.open_page(camera)
    assert camera.word(camera.mod_address('xpp_menu_status')) == 0
    nav.rail_to(camera, nav.tab_index(camera, SHOOTING))
    nav.goto_row(camera, ROW)


def _open_editor(camera):
    """MENU/OK on the Focal row: stock's INTERVAL/NUMBER OF TIMES, its cursor on the hour."""
    handoff.press_ok(camera, lambda: stock_shows(camera, HOUR), "stock's INTERVAL/NUMBER OF TIMES")


def _column(camera, control, setting):
    camera.press(control, until=lambda: stock_setting(camera) == setting, description=f'the column of {setting:#x}')


def _choose_shortest(camera):
    """00 m 01 s and 002, from the hour."""
    _column(camera, 'right', MINUTE)
    camera.press('down', until=lambda: _numbers(camera)[MINUTE] == 0, description='00 m to be stored')
    _column(camera, 'right', SECOND)
    _column(camera, 'right', TIMES)
    camera.press('up', until=lambda: _numbers(camera)[TIMES] == 2, description='002 to be stored')
    assert _numbers(camera) == SHORTEST, _numbers(camera)


@still_capture_inputs
@walkthrough('Start an interval timer run of two pictures from the Focal menu on the X-S10', role='test')
def interval_run(camera, guide):
    camera.prepare_still_capture()
    camera.wait_until(lambda: not _running(camera), 'no run', seconds=1)
    before = _photographs(camera)
    _to_row(camera)
    assert _numbers(camera) == AS_FOUND, _numbers(camera)
    _open_editor(camera)
    with guide.step("MENU/OK on INTERVAL TIMER SHOOTING: stock's INTERVAL/NUMBER OF TIMES"):
        pass
    _choose_shortest(camera)
    with guide.step('An interval of 00 m 01 s, 002 times'):
        pass
    camera.press('menu_ok', until=lambda: stock_setting(camera) == START_HOUR, description='START WAITING TIME')
    with guide.step('MENU/OK (END): START WAITING TIME'):
        assert not _running(camera) and _numbers(camera) == SHORTEST, _numbers(camera)
    # The run is over soon after its key here, so it is watched in the hand-over guides' small steps.
    camera.set_input('menu_ok_button', 'pressed', edge=True)
    handoff.until(camera, lambda: _running(camera), 5, 'the run to start')
    # Stock's menu closes at the run's flag, a moment before it or after it.
    handoff.until(camera, lambda: not camera.menu_open(), MENU_CLOSES, "stock's menu to close")
    assert _running(camera), 'the run ended before its menu closed'
    handoff.let_go(camera)
    handoff.until(camera, lambda: not _running(camera), RUN_SECONDS, 'the run to end')
    camera.wait_until(lambda: len(_photographs(camera) - before) == 2, 'two photographs on the SD card', seconds=15)
    with guide.step('The run took its two pictures and ended'):
        pass
    camera.settle(camera._execution['page_quiet_instructions'])
    assert len(_photographs(camera) - before) == 2 and not _running(camera)
    _to_row(camera)
    with guide.step('The Focal menu opens again after the run'):
        assert _numbers(camera) == SHORTEST, _numbers(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


@walkthrough("DISP/BACK out of the interval timer's two screens starts nothing on the X-S10", role='test')
def interval_leave(camera, guide):
    camera.set_mode_dial('M')
    _to_row(camera)
    _open_editor(camera)
    _choose_shortest(camera)
    camera.press('back', until=lambda: stock_setting(camera) not in NUMBERS, description="stock's list")
    with guide.step('DISP/BACK out of INTERVAL/NUMBER OF TIMES: the numbers are as they were'):
        assert _numbers(camera) == AS_FOUND, _numbers(camera)
    leave_stock(camera)
    _to_row(camera)
    _open_editor(camera)
    _choose_shortest(camera)
    camera.press('menu_ok', until=lambda: stock_setting(camera) == START_HOUR, description='START WAITING TIME')
    _column(camera, 'right', START_MINUTE)
    camera.press('up', until=lambda: _numbers(camera)[START_MINUTE] == 1, description='01 m to be stored')
    camera.press('back', until=lambda: stock_setting(camera) == HOUR, description='INTERVAL/NUMBER OF TIMES again')
    with guide.step('DISP/BACK out of START WAITING TIME: INTERVAL/NUMBER OF TIMES again'):
        assert _numbers(camera) == {**SHORTEST, START_MINUTE: 1}, _numbers(camera)
    camera.press('back', until=lambda: stock_setting(camera) not in NUMBERS, description="stock's list")
    assert _numbers(camera) == AS_FOUND, _numbers(camera)
    leave_stock(camera)
    _to_row(camera)
    with guide.step('The Focal menu opens again and no run is on'):
        assert _numbers(camera) == AS_FOUND and not _running(camera), _numbers(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0, camera.focal_health()

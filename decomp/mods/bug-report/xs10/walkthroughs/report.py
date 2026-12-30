"""X-S10 3.11: the DRIVE button opens a bug report when held, and a tap still opens stock's drive popup.

The report key is the target's delete control (targets/xs10-311.json delete_control, the DRIVE button), and
DISP/BACK is the body's DISP_B control (tools.bringup.applicability). On X-Processor 4 the keys reach bug-report's
filter through lib/input's key filter chain, which lib/menu's key step runs (lib/menu/xpp/input.c).

- A hold: after 1.5 s the report shows (the X70_SHARED report_visible word) and stock opens nothing under it;
  DISP/BACK's press closes it.
- A tap: the filter keeps the press while it times the hold, and a release before 1.5 s gives stock the whole key
  back (FM_Input_sendToStock through lib/menu's key poster). Stock opens its drive popup (STILL IMAGE, CH, CL,
  ISO/WB BKT, BKT, HDR, panorama, multiple exposure) as for a tap the filter does not keep: in the emulator both
  set stock's menu flag, and the open-table word reads DRIVE_POPUP, the option table of the popup's highlighted
  row 0 (STILL IMAGE) (emulator, 2026-12-20, mode dial on AUTO and on M). DISP/BACK closes the popup; the
  open-table word keeps its last table, so the menu flag tells open from closed.
- A tap while another of the camera's keys is down (the shutter button half pressed): the key the filter gives
  back is the camera's own DRIVE key, late, so it reaches stock at once and does not wait for the other key's
  release (lib/menu's xpp_menu_post_given_back_key). Stock opens the drive popup for a DRIVE press while the
  shutter button is half pressed (stock boot, no mods, emulator, 2026-12-22: the menu flag is 1 and the open
  table is DRIVE_POPUP with the half press still held), so the tap opens it here too. lib/menu's injected-key
  count shows the delivery: two more, the press and the release, while the shutter button is still held.
- SET UP > DEVTOOLS > BUG REPORT SHORTCUT on the Focal page: at OFF the filter leaves the DRIVE key to stock, so
  the press opens stock's drive popup at once and a hold of more than 1.5 s shows no report; at ON the hold shows it.
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

ITEM, ROW = 'bug_report_shortcut', 'BUG REPORT SHORTCUT'
OFF, ON = 0, 1
HOLD_SECONDS = 1.5
SHOWN_SECONDS = 1    # the longest from the hold's end to the report: taking the picture ends after 0.4 s at most
EARLY_SECONDS = 0.05    # the filter sees the press a few ms before the scanner's byte is read here
TICKS_PER_SECOND = 54_000_000    # the guest clock the hold timer runs on
DRIVE_POPUP = 0x01500770    # the drive popup (DRV_TBL 0x015011d8) with row 0 highlighted


def keys(camera):
    from tools.bringup.applicability import back_control, controls, delete_control, target_delete_control
    present = controls(camera.catalog.data['body_id'])
    report = delete_control(present, target_delete_control(camera.catalog.firmware_id))
    return report, back_control(present)


def visible(camera):
    return camera.word(camera.symbols['report_visible']) != 0


def hold_opens_report(camera, control):
    """Hold `control` until the report shows, then release it, timed on the guest clock bug-report's timer runs on.
    `wait_until(seconds=)` counts all cores' instructions instead, and never more than the body's render budget, 1 G
    here. On the resting shooting screen, once the Focal page was open, that is 1.6 s of guest time in a build with
    hardware-divide (620 M instructions a second) and 1.33 s in one without it (750 M): there the wait ended before the
    1.5 s hold did, and the release made a tap of it (emulator, 2026-12-28). Stock must get nothing of the key
    meanwhile, and the report may come neither early nor late."""
    camera.set_input(control, 'pressed', edge=True)
    start, stock = camera.board.virtual_ticks, []

    def held():
        return (camera.board.virtual_ticks - start) / TICKS_PER_SECOND

    def ended():
        stock.append(camera.menu_open())
        return visible(camera) or held() >= HOLD_SECONDS + SHOWN_SECONDS
    camera.wait_until(ended, 'the bug report to show', instruction_limit=HOLD_LIMIT)
    seconds = held()
    assert visible(camera), f'no bug report after the key was held for {seconds:.2f} s: {camera.state()}'
    assert seconds >= HOLD_SECONDS - EARLY_SECONDS, f'the bug report showed after {seconds:.2f} s'
    camera.set_input(control, 'released', edge=False)
    assert not any(stock) and camera.menu_open() == 0, 'stock opened its drive popup under the report'


def tap(camera, control):
    camera.set_input(control, 'pressed', edge=True)
    camera.set_input(control, 'released', edge=False)


@walkthrough('Hold DRIVE for a bug report and close it with DISP/BACK; a DRIVE tap still opens the drive popup')
def drive_hold_and_tap(camera, guide):
    from emulator.viewer.xt4_212.stock_menu import StockMenu
    menu = StockMenu(camera)
    report, back = keys(camera)
    assert not visible(camera) and camera.menu_open() == 0
    with guide.step('Hold the DRIVE button: the bug report shows'):
        hold_opens_report(camera, report)
    with guide.step('Press DISP/BACK to close the bug report'):
        tap(camera, back)
        camera.wait_until(lambda: not visible(camera), 'the bug report to close', seconds=3)
        assert camera.menu_open() == 0
    with guide.step('Tap the DRIVE button: the stock drive popup opens'):
        tap(camera, report)
        camera.wait_until(lambda: camera.menu_open() == 1, 'the drive popup to open', seconds=3)
        assert menu.node() == DRIVE_POPUP and not visible(camera), hex(menu.node())
    with guide.step('Press DISP/BACK to close the drive popup'):
        tap(camera, back)
        camera.wait_until(lambda: camera.menu_open() == 0, 'the drive popup to close', seconds=3)
        assert not visible(camera)


HOLD_LIMIT = 6_000_000_000  # instructions for a 2.5 s hold, about 10 a guest tick
HALF_HOLD = 600_000_000     # instructions the half press is held before the tap


@walkthrough('A DRIVE tap reaches stock while the shutter button is half pressed')
def drive_tap_while_half_pressed(camera, guide):
    from emulator.viewer.xt4_212.stock_menu import StockMenu
    menu = StockMenu(camera)
    report, back = keys(camera)
    injected = lambda: camera.word(camera.mod_address('xpp_menu_injected_keys'))
    assert not visible(camera) and camera.menu_open() == 0
    half, _ = camera._hold('shutter_half', HALF_HOLD)
    try:
        before = injected()
        with guide.step('Half press the shutter button and hold it, then tap DRIVE: stock gets the tap at once'):
            tap(camera, report)
            camera.wait_until(lambda: injected() == before + 2,
                              'the DRIVE tap to reach stock while the shutter button is held', seconds=2)
            camera.wait_until(lambda: camera.menu_open() == 1, 'the drive popup to open', seconds=3)
            assert menu.node() == DRIVE_POPUP and not visible(camera), hex(menu.node())
    finally:
        camera._release('shutter_half', half)
    with guide.step('Release the shutter button'):
        for _ in range(3):
            if camera.menu_open() == 0:
                break
            tap(camera, back)
            camera.wait_until(lambda: camera.menu_open() == 0, 'the drive popup to close', seconds=3)
        assert injected() == before + 2 and not visible(camera)


def _choose(camera, guide, choice, label):
    """SET UP > DEVTOOLS > BUG REPORT SHORTCUT on the Focal page: apply `label`, then leave the page."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'DEVTOOLS')
    nav.open_picker(camera, ROW)
    nav.move_choice(camera, choice)
    assert nav.choice_label(camera) == label, (nav.choice_label(camera), label)
    with guide.step(f'Choose SET UP > DEVTOOLS > {ROW} > {label}'):
        nav.apply_choice(camera, choice)
    nav.wait_row_shows(camera, ROW, label)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.mod_value('report_enabled') == choice, camera.mod_value('report_enabled')


@walkthrough('Turn BUG REPORT SHORTCUT off and on: DRIVE is stock\'s own key, then opens the bug report again',
             role='test')
def shortcut_row(camera, guide):
    from emulator.viewer.xt4_212.stock_menu import StockMenu
    menu = StockMenu(camera)
    report, back = keys(camera)
    assert camera.mod_value('report_enabled') == ON
    _choose(camera, guide, OFF, 'OFF')

    def stock_key(camera, guide):
        shown = []
        with guide.step('Hold the DRIVE button: stock opens its drive popup and no bug report shows'):
            camera.set_input(report, 'pressed', edge=True)
            camera.wait_until(lambda: camera.menu_open() == 1, 'the drive popup to open under the held key',
                              seconds=HOLD_SECONDS)
            start = camera.board.virtual_ticks
            hold = int((HOLD_SECONDS + 1) * TICKS_PER_SECOND)

            def held():
                shown.append(visible(camera))
                return camera.board.virtual_ticks - start >= hold
            camera.wait_until(held, 'the hold to pass 1.5 s', instruction_limit=HOLD_LIMIT)
            camera.set_input(report, 'released', edge=False)
            assert not any(shown) and not visible(camera), 'a bug report showed with the shortcut off'
            assert camera.menu_open() == 1 and menu.node() == DRIVE_POPUP, hex(menu.node())
        with guide.step('Press DISP/BACK to close the drive popup'):
            tap(camera, back)
            camera.wait_until(lambda: camera.menu_open() == 0, 'the drive popup to close', seconds=3)
    camera.verify_option(ITEM, OFF, stock_key)
    _choose(camera, guide, ON, 'ON')

    def report_key(camera, guide):
        with guide.step('Hold the DRIVE button: the bug report shows'):
            hold_opens_report(camera, report)
        with guide.step('Press DISP/BACK to close the bug report'):
            tap(camera, back)
            camera.wait_until(lambda: not visible(camera), 'the bug report to close', seconds=3)
    camera.verify_option(ITEM, ON, report_key)
    assert camera.focal_health().error == 0

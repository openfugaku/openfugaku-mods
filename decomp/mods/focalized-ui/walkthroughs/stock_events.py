"""Stock events in the middle of a Focal surface.

After each event, within its deadline, either Focal draws its surface on the
output stock shows, laid out afresh, or stock owns the display with a reason
in FM_FocalDisplayStatus. Focal never keeps a frame on a display stock owns."""
from emulator.viewer.shutter import TICKS_PER_SECOND
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked, needs_stock

STOCK, LCD, EVF = 0, 1, 2
# Stock's eye-sensor switch lights the new panel within about 700 ms.
SWITCH_MS = 1000


def _status(camera):
    base = camera.symbols['FM_FocalDisplayStatus']
    head = camera.word(base + 4)
    return dict(owner=head & 0xff, reason=head >> 8 & 0xff,
                generation=camera.word(base + 8), drawn=camera.word(base + 12),
                failure=camera.word(base + 20))


def _debug_key(camera, line):
    """Stock's USB debug key line ("EYE_SEN ON"): the callback a USB debug
    connect registers, called with the parsed words. The words go just below
    the scanner-context stub, in the mod region's unused tail."""
    from emulator.testbed.guest_calls import guest_call
    key, value = line.split(' ')
    text = camera.board.scoped_scanner_context[0] - 0x40
    camera.board.write_memory(text, key.encode() + b'\0' + value.encode() + b'\0')
    assert guest_call(camera.board, camera.symbols['usb_debug_event_name_callback'],
                      text, text + len(key) + 1, 0, timeout_instructions=400_000_000), line


def _owner_settles(camera, owner, description):
    camera.wait_until(lambda: _status(camera)['owner'] == owner, description, seconds=4,
                      track_frames=False)
    return _status(camera)


@needs_linked('FM_FocalDisplayStatus')
@needs_stock('usb_debug_event_name_callback')
@walkthrough('The eye sensor moves an open menu to the viewfinder and back', role='test')
def eye_sensor_open_menu(camera, guide):
    camera.return_to_shooting()
    camera.press('menu', navigation=True)
    assert camera.menu_is_open()
    before, row = _status(camera), camera.menu()
    assert before['owner'] == LCD, before

    _debug_key(camera, 'EYE_SEN ON')
    camera.advance_ticks(SWITCH_MS * TICKS_PER_SECOND // 1000)
    # No guide step while the viewfinder shows: captures read the LCD.
    camera.wait_until(lambda: _status(camera)['owner'] == EVF and
                      _status(camera)['drawn'] != before['drawn'],
                      'Focal draws in the viewfinder', seconds=4, track_frames=False)
    evf, evf_phase = _status(camera), _phase(camera)

    _debug_key(camera, 'EYE_SEN OFF')
    camera.advance_ticks(SWITCH_MS * TICKS_PER_SECOND // 1000)
    lcd = _owner_settles(camera, LCD, 'Focal owns the LCD again')
    camera.wait_until(lambda: _status(camera)['drawn'] != evf['drawn'],
                      'a new frame on the LCD', seconds=4, track_frames=False)
    with guide.step('In the viewfinder Focal drew the open menu afresh'):
        assert evf['generation'] > before['generation'], (before, evf)
        assert evf['failure'] == 0, evf
        assert evf_phase == OPEN, evf_phase
    with guide.step('Back on the LCD Focal draws a new frame and nothing failed'):
        after = _status(camera)
        assert after['failure'] == 0, after
        assert _phase(camera) == OPEN and camera.menu() == row, (row, camera.menu())
    camera.half_press_shutter()
    camera.return_to_shooting()
    guide.report['eye_sensor_open_menu'] = dict(before=before, evf=evf, lcd=lcd)


CLOSED, OPEN, CLOSING = 0, 2, 5


def _phase(camera):
    return camera.word(camera.symbols['Focalized_sessionPhase'])


def _settled(camera, description):
    """The session leaves its transitions within CLOSING's deadline and
    nothing failed: Focal draws on a display it owns, or stock has it."""
    camera.wait_until(lambda: _phase(camera) in (CLOSED, OPEN), description, seconds=4,
                      track_frames=False)
    status = _status(camera)
    assert status['failure'] == 0, status
    if camera.focalized_ui_display.owns_display(camera.board):
        assert status['owner'] != STOCK, status
    return status


@needs_linked('FM_FocalDisplayStatus')
@walkthrough("MENU first after boot opens FUJIMOD's menu with nothing failed", role='test')
def boot_menu(camera, guide):
    # Kit 152d, X-E2S, 2026-12-10: after a USB restart the first MENU latched
    # -216 (a stock frame under the session) 9 ms after the menu's first GL
    # frame, with no Q opened; every later MENU opened stock's menu.
    camera.return_to_shooting()
    camera.press('menu', navigation=True)
    camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board),
                      'the GL menu as the first input after boot', seconds=4)
    # Stock keeps drawing live view behind the menu: a second of it.
    later = camera.board.virtual_ticks + TICKS_PER_SECOND
    camera.wait_until(lambda: camera.board.virtual_ticks >= later,
                      'a second of live view behind the open menu', seconds=2, until_tick=later,
                      track_frames=False)
    with guide.step("MENU opens FUJIMOD's menu and nothing failed"):
        status = _settled(camera, 'the first menu after boot')
        assert _phase(camera) == OPEN and status['owner'] == LCD, status
    camera.press('back', navigation=True)
    _settled(camera, 'the first menu closed')
    camera.press('menu', navigation=True)
    with guide.step("MENU opens FUJIMOD's menu again"):
        camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board),
                          'the GL menu again', seconds=4)
        assert _status(camera)['failure'] == 0, _status(camera)
    camera.press('back', navigation=True)
    camera.return_to_shooting()


@needs_linked('FM_FocalDisplayStatus')
@walkthrough('A half-press closes the open menu to live view and Focal redraws', role='test')
def half_press_open_menu(camera, guide):
    camera.return_to_shooting()
    camera.press('menu', navigation=True)
    assert camera.menu_is_open()
    camera.half_press_shutter()
    with guide.step('The menu closes to stock with nothing left waiting'):
        status = _settled(camera, 'the menu closed after the half-press')
        assert _phase(camera) == CLOSED and status['owner'] == LCD, status
    camera.return_to_shooting()


@needs_linked('FM_FocalDisplayStatus')
@walkthrough('MENU pressed while the menu closes reopens or stays closed, never stuck', role='test')
def menu_while_closing(camera, guide):
    camera.return_to_shooting()
    camera.press('menu', navigation=True)
    assert camera.menu_is_open()
    camera.press('back', capture=False)
    closing = _phase(camera)
    camera.press('menu', capture=False)
    guide.report['menu_while_closing'] = dict(phase_after_back=closing)
    with guide.step('MENU during CLOSING ends in a settled session'):
        _settled(camera, 'the session after MENU during CLOSING')
    if _phase(camera) == OPEN:
        camera.press('back', capture=False)
        _settled(camera, 'the reopened menu closed')
    camera.return_to_shooting()


@needs_linked('FM_FocalDisplayStatus')
@walkthrough('DISP/BACK in live view keeps the display owner and draws nothing stale', role='test')
def disp_back_shooting(camera, guide):
    camera.return_to_shooting()
    before = _status(camera)
    for _ in range(3):
        camera.press('back', capture=False)
        status = _settled(camera, 'live view after DISP/BACK')
    with guide.step('DISP/BACK changes stock\'s display without changing its owner'):
        assert status['owner'] == before['owner'] == LCD, (before, status)
        assert status['generation'] == before['generation'], (before, status)


QUIET_SECONDS = 2


def _q_is_still(camera):
    """Stock's display is neither drawn under Q nor laid out by Focal while Q
    is open: kit 152c redrew Q for every stock live-view change, 25 frames in
    2 s, until the UI task starved USB."""
    before = _status(camera)
    camera.advance_ticks(QUIET_SECONDS * TICKS_PER_SECOND)
    after = _status(camera)
    assert _phase(camera) == OPEN, _phase(camera)
    assert after['failure'] == 0, after
    assert after['drawn'] == before['drawn'], (before, after)


@needs_linked('FM_FocalDisplayStatus')
@walkthrough('Q owns live view on the LCD alone: no redraw without input', role='test')
def lcd_q_still(camera, guide):
    camera.return_to_shooting()
    camera.press('q', capture=False)
    # Q's opening settles within about 4 s: its frames and the settings
    # stock applies once it opens.
    camera.advance_ticks(4 * TICKS_PER_SECOND)
    with guide.step('Q owns the LCD alone: with no input Focal draws nothing new'):
        _q_is_still(camera)
    camera.press('back', capture=False)
    _settled(camera, 'Q closed')
    camera.return_to_shooting()


@needs_linked('FM_FocalDisplayStatus')
@needs_stock('usb_debug_event_name_callback')
@walkthrough('Q opens and closes in the viewfinder after the menu was used there', role='test')
def eye_sensor_q(camera, guide):
    camera.return_to_shooting()
    _debug_key(camera, 'EYE_SEN ON')
    camera.advance_ticks(SWITCH_MS * TICKS_PER_SECOND // 1000)
    # No capture while the viewfinder shows: captures read the LCD.
    # Kit 151's sequence before Q: the menu, DOWN six times, a warm reopen.
    for key in ('menu',) + ('down',) * 6 + ('back', 'menu', 'back'):
        camera.press(key, capture=False)
        camera.advance_ticks(TICKS_PER_SECOND // 2)
    camera.advance_ticks(2 * TICKS_PER_SECOND)
    before = _status(camera)
    samples = []
    camera.press('q', capture=False)
    for _ in range(30):
        camera.advance_ticks(TICKS_PER_SECOND // 10)
        samples.append((_phase(camera), _status(camera)))
    opened = samples[-1]
    with guide.step('Q owns the viewfinder alone: with no input Focal draws nothing new'):
        _q_is_still(camera)
    for key in ('right', 'right', 'back'):
        camera.press(key, capture=False)
    camera.advance_ticks(TICKS_PER_SECOND)
    closed = (_phase(camera), _status(camera))
    _debug_key(camera, 'EYE_SEN OFF')
    camera.advance_ticks(SWITCH_MS * TICKS_PER_SECOND // 1000)
    guide.report['eye_sensor_q'] = dict(before=before, opened=opened, closed=closed)
    with guide.step('Q opened in the viewfinder and nothing failed'):
        assert opened[0] == OPEN and opened[1]['owner'] == EVF, opened
        assert opened[1]['failure'] == before['failure'], (before, opened)
    with guide.step('BACK closed Q and Focal still owns the viewfinder'):
        assert closed[0] == CLOSED and closed[1]['owner'] == EVF, closed
    camera.return_to_shooting()

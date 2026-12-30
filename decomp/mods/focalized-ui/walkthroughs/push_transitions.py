"""Native input and composed GPU frames for the three screen transitions."""
import json

from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_capability
from tools.walkthroughs.fixtures import SETTINGS, card_files
from tools.focalized_ui.model import PushObservation
from tools.walkthroughs.touch import touch_down, touch_move, touch_up, touch_wait
from .hero import _app_snapshot, _published_snapshot

POPUP, SHEET, PAGE = range(3)
# These guides check the motion itself; a quick run otherwise boots with MENU
# ANIMATIONS OFF, and pages then open with none.
ANIMATED = {SETTINGS: json.dumps({'animations': {'enabled': True}}).encode()}


def peek(camera):
    return camera.focalized_ui_menu.push(camera.board)


def observation(camera):
    camera.wait_until(lambda: peek(camera) is not None, 'applied push layer properties')
    return peek(camera)


def close_to(value, expected):
    assert abs(value - expected) < .002, (value, expected)


def assert_geometry(value, kind):
    assert value.kind == kind
    close_to(value.underneath_x, 0)
    if kind == SHEET:
        close_to(value.underneath_scale, 1 - .08 * value.progress)
        close_to(value.underneath_y, 480 * .03 * value.progress)
        close_to(value.scrim, .4 * value.progress)
    else:
        close_to(value.underneath_scale, 1)
        close_to(value.underneath_y, 0)
        if kind == PAGE:
            close_to(value.scrim, .4 * value.progress)


def rest(camera, kind, progress=1):
    camera.wait_until(lambda: (value := peek(camera)) is not None and value.kind == kind
                      and not value.moving and abs(value.progress - progress) < .001
                      and not camera.word(camera.symbols['FM_FocalHost_animationRunning']),
                      'the push transition at rest')
    value = observation(camera)
    assert_geometry(value, kind)
    return value


def dismissed(camera):
    # The presentation record is retired at the end of its exit animation;
    # after that, the push observation belongs to the underlying page (or is
    # empty), rather than a settled presentation at progress zero.
    camera.wait_until(lambda: (page := _app_snapshot(camera)) is not None
                      and not page.popup_open
                      and not camera.word(camera.symbols['FM_FocalHost_animationRunning']),
                      'the presentation to dismiss')


def capture(camera, guide, name):
    from emulator.viewer.x70_110.focalized_ui_display import FocalizedUIDisplay
    from emulator.viewer.x70_110.lcd_panel import lcd_instance
    from fujimod.recording import capture_scanout

    display = FocalizedUIDisplay.from_symbols(camera.symbols, camera.board)
    assert display.frame_count(camera.board) > 0
    frame = capture_scanout(camera.board.native, instance=lcd_instance(camera.board), diagnostics=False)
    assert frame is not None
    (guide.output / f'{name}.png').write_bytes(frame.png())
    value = observation(camera)
    (guide.output / f'{name}.json').write_text(json.dumps(
        {key: getattr(value, key) for key, _ in PushObservation._fields_}, indent=2) + '\n')


def open_page(camera, guide, kind):
    assert camera.word(camera.symbols['menu_animations_enabled']), \
        'MENU ANIMATIONS is OFF: declare @card_files(ANIMATED)'
    before = observation(camera).sequence
    camera.press_and_wait('ok', lambda: (value := peek(camera)) is not None
                          and value.sequence > before and value.kind == kind,
                          'the native push to start')
    rest(camera, kind)


def back_pan(camera, guide, kind, start, distance):
    x, y = start
    touch_down(camera, start)
    touch_wait(camera, .03)
    for fraction in (.33, .66, 1):
        touch_move(camera, (round(x + distance * fraction), y))
        touch_wait(camera, .04)
    touch_wait(camera, .25)
    value = observation(camera)
    assert value.moving and .3 < value.progress < .8, (value.moving, value.progress)
    assert_geometry(value, kind)
    capture(camera, guide, 'tracking')
    if kind == PAGE:
        from PIL import Image
        image = Image.open(guide.output / 'tracking.png').convert('RGB')
        edge = round(value.front_x)
        # The title band is flat on both sides. The real GPU scanout must
        # darken toward its leading edge, beyond its own pixels. Sampled in
        # the band's foot, below its letters.
        y = round(_published_snapshot(camera).title_height) - 8
        far = image.getpixel((edge - 14, y))[0]
        near = image.getpixel((edge - 1, y))[0]
        front = image.getpixel((edge + 1, y))[0]
        assert far <= front - 3 and near <= far - 3, (edge, front, far, near)
    # Reverse before release to exercise cancel independently of the measured
    # release predictor's velocity history.
    for fraction in (.8, .6, .4):
        touch_move(camera, (round(x + distance * fraction), y))
        touch_wait(camera, .04)
    touch_up(camera, (round(x + distance * .4), y))
    rest(camera, kind)


def complete_back_pan(camera, start):
    x, y = start
    touch_down(camera, start)
    touch_wait(camera, .02)
    for offset in (80, 160, 240):
        touch_move(camera, (x + offset, y))
        touch_wait(camera, .02)
    touch_up(camera, (x + 240, y))


@walkthrough('Keep the menu fixed beneath an option popup', role='test')
@card_files(ANIMATED)
@needs_capability('touchscreen')
def popup(camera, guide):
    camera.select_menu_item(ref(menu='ui_setup_menu_node', key=0x44))
    open_page(camera, guide, POPUP)
    with guide.step('View SOUND & FLASH'):
        assert _published_snapshot(camera).popup_open
        assert_geometry(observation(camera), POPUP)
    page = _published_snapshot(camera)
    _, y = page.option_center(0)
    x = round(page.popup_left + page.popup_width / 4)
    back_pan(camera, guide, POPUP, (x, y), 120)
    with guide.step('Cancel the back pan'):
        assert _published_snapshot(camera).popup_open
    camera.press('back', navigation=True)
    dismissed(camera)
    with guide.step('Return to the fixed menu'):
        assert not _published_snapshot(camera).popup_open


@walkthrough('Recede the menu beneath a display checklist sheet', role='test')
@card_files(ANIMATED)
@needs_capability('touchscreen')
def sheet(camera, guide):
    camera.select_menu_item(ref(menu=0x15))
    open_page(camera, guide, SHEET)
    with guide.step('View DISPLAY CUSTOM SETTING'):
        assert _published_snapshot(camera).popup_open
        assert_geometry(observation(camera), SHEET)
    back_pan(camera, guide, SHEET, (200, 220), 310)
    with guide.step('Cancel the sheet back pan'):
        assert _published_snapshot(camera).popup_open
    complete_back_pan(camera, (200, 220))
    camera.wait_until(lambda: (page := _app_snapshot(camera)) is not None and not page.popup_open,
                      'the sheet back gesture to close the checklist')
    dismissed(camera)
    with guide.step('Restore the menu after closing the sheet'):
        assert camera.focalized_ui_menu.open(camera.board)


@walkthrough('Push a full Fn page over the fixed menu and rail', role='test')
@card_files(ANIMATED)
@needs_capability('touchscreen')
def page(camera, guide):
    camera.select_menu_item(ref(menu='ui_qfn_fn_buttons_node'))
    parent_depth = _published_snapshot(camera).depth
    open_page(camera, guide, PAGE)
    with guide.step('View FUNCTION (Fn) SETTING'):
        assert _published_snapshot(camera).depth == parent_depth + 1
        assert_geometry(observation(camera), PAGE)
    back_pan(camera, guide, PAGE, (200, 240), 330)
    with guide.step('Cancel the page back pan'):
        assert _published_snapshot(camera).depth == parent_depth + 1
    complete_back_pan(camera, (200, 240))
    camera.wait_until(lambda: (page := _app_snapshot(camera)) is not None and page.depth == parent_depth,
                      'the page back gesture to return to BUTTON/DIAL SETTING')
    rest(camera, PAGE, 0)
    with guide.step('Return to BUTTON/DIAL SETTING'):
        assert camera.focalized_ui_menu.open(camera.board)


@walkthrough('Push both interval editors and cancel to the shooting menu', role='test')
@card_files(ANIMATED)
def interval(camera, guide):
    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8e))
    open_page(camera, guide, PAGE)
    with guide.step('View INTERVAL/NUMBER OF TIMES'):
        assert _published_snapshot(camera).editor_open
    open_page(camera, guide, PAGE)
    with guide.step('View START WAITING TIME'):
        assert _published_snapshot(camera).editor_open
        assert_geometry(observation(camera), PAGE)
    # Like stock, BACK on START WAITING TIME returns to the interval page.
    camera.press('back', navigation=True)
    with guide.step('Return to INTERVAL/NUMBER OF TIMES'):
        assert _published_snapshot(camera).editor_open
    camera.press('back', navigation=True)
    camera.wait_until(lambda: (page := _app_snapshot(camera)) is not None and not page.editor_open,
                      'canceling the interval editor')
    rest(camera, PAGE, 0)
    with guide.step('Return to SHOOTING MENU'):
        assert camera.focalized_ui_menu.open(camera.board)


@walkthrough('Keep the Fn page back control and return from its option window', role='test')
@card_files(ANIMATED)
def fn_window(camera, guide):
    camera.select_menu_item(ref(menu='ui_qfn_fn_buttons_node'))
    open_page(camera, guide, PAGE)
    with guide.step('View FUNCTION (Fn) SETTING with its title-bar back control'):
        page = _published_snapshot(camera)
        assert page.text(page.title) == 'FUNCTION (Fn) SETTING'
        assert_geometry(observation(camera), PAGE)
    camera.select_menu_item(ref(menu='ui_qfn_fn_buttons_node', key=0))
    open_page(camera, guide, SHEET)
    camera.press('left', navigation=True)
    dismissed(camera)
    rest(camera, PAGE)
    with guide.step('Return from Fn1 BUTTON SETTING to the full Fn page'):
        page = _published_snapshot(camera)
        assert page.text(page.title) == 'FUNCTION (Fn) SETTING' and not page.popup_open


@walkthrough('Push an AUTOFOCUS submenu over the fixed root and rail', role='test')
@card_files(ANIMATED)
@needs_capability('touchscreen')
def submenu(camera, guide):
    camera.select_menu_item(ref(menu='ui_shooting_menu_node', key=0x8d))
    parent = _published_snapshot(camera)
    open_page(camera, guide, PAGE)
    with guide.step('AUTOFOCUS SETTING fills the screen without a rail'):
        page = _published_snapshot(camera)
        assert page.depth == parent.depth + 1
        assert page.rows_left == 0 and page.rows_width == 720, (page.rows_left, page.rows_width)
        assert camera.menu()['screen_kind'] == 'full_page'
        assert_geometry(observation(camera), PAGE)
    back_pan(camera, guide, PAGE, (200, 240), 330)
    with guide.step('Cancel the submenu back pan'):
        assert _published_snapshot(camera).depth == parent.depth + 1
    complete_back_pan(camera, (200, 240))
    camera.wait_until(lambda: (page := _app_snapshot(camera)) is not None
                      and page.depth == parent.depth, 'the submenu back pan to restore the root')
    rest(camera, PAGE, 0)
    with guide.step('Restore the shooting menu and its rail'):
        page = _published_snapshot(camera)
        assert page.rows_left > 0 and page.text(page.focused_label) == 'AUTOFOCUS SETTING'

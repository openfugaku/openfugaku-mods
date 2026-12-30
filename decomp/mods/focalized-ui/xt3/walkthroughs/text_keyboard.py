"""X-T3 5.11: the text keyboard over the Focal menu. SET UP > SAVE DATA SET-UP > COPYRIGHT INFO > ENTER AUTHOR'S INFO
opens it over the list: type two characters, delete one, confirm with the return key, and open it again. The reopened
keyboard reads the stored string back through stock's string getter, so its text is the stored value."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_capability
from tools.walkthroughs.text_entry import published_keyboard as _state  # the one reader of FM_TextEntryState

from emulator.viewer.xt3_511 import focal_nav as nav

SET_UP = 5
ROW = "ENTER AUTHOR'S INFO"
KEY_DELETE, KEY_RETURN = 'delete', 'return'
TITLE_HEIGHT, SCREEN = 48, (720, 480)


def _press(camera, control, until, description):
    """Press `control` until `until` holds. The page draws the keyboard's icons on the UI task the first time it opens, and a
    press that lands meanwhile is not read, so it is pressed again."""
    for _ in range(12):
        try:
            camera.press(control, until=until, description=description, instruction_limit=1_500_000_000)
            return
        except TimeoutError:
            continue
    raise AssertionError(f'{description}: {control} had no effect')


def _opened(camera):
    return _state(camera)['opened']


def _focus(camera, index):
    """Move the focus ring to key `index` of the layer shown: to its row, then along it."""
    for _ in range(40):
        current = _state(camera)
        focus, keys = current['focus'], current['keys']
        if focus == index:
            return
        row, wanted = keys[focus]['row'], keys[index]['row']
        if row != wanted:
            direction = 'down' if wanted > row else 'up'
        else:
            direction = 'right' if keys[index]['left'] > keys[focus]['left'] else 'left'
        _press(camera, direction, lambda focus=focus: _state(camera)['focus'] != focus,
               f'the focus ring to move {direction}')
    raise AssertionError(f'key {index} unreachable from {_state(camera)}')


def _press_key(camera, index, text):
    """Focus key `index` and press OK on it; the text becomes `text`."""
    _focus(camera, index)
    _press(camera, 'menu_ok', lambda: _state(camera)['text'] == text, f'the text {text!r}')


def _character(camera, character):
    keys = _state(camera)['keys']
    return next(i for i, key in enumerate(keys) if key['character'] == character)


def _kind(camera, kind):
    keys = _state(camera)['keys']
    return next(i for i, key in enumerate(keys) if key['kind'] == kind)


def _key_box(camera, index):
    """Key `index`'s hit box on screen once the keyboard rests on it: under the title band, in key order."""
    from tools.focalized_ui.drawn_text import drawn_hit_boxes
    count = len(_state(camera)['keys'])
    found = []

    def resting():
        for layer in reversed(drawn_hit_boxes(camera.board, camera.symbols)):
            keys = [hit[1] for hit in layer if hit[1][1] >= TITLE_HEIGHT]
            if len(keys) == count and all(x1 <= SCREEN[0] and y1 <= SCREEN[1] for _, _, x1, y1 in keys):
                found[:] = keys
                return True
        return False

    camera.wait_until(resting, 'the keyboard keys on screen')
    return found[index]


def _back_box(camera):
    """The back button's hit box: the keyboard layer's box over the title band's start."""
    from tools.focalized_ui.drawn_text import drawn_hit_boxes
    count = len(_state(camera)['keys'])
    found = []

    def resting():
        for layer in reversed(drawn_hit_boxes(camera.board, camera.symbols)):
            keys = [hit[1] for hit in layer if hit[1][1] >= TITLE_HEIGHT]
            bands = [hit[1] for hit in layer if hit[1][1] < TITLE_HEIGHT]
            if len(keys) == count and bands:
                found[:] = [min(bands)]
                return True
        return False

    camera.wait_until(resting, 'the back button on screen')
    return found[0]


def _touch_back(camera):
    """Tap key 'a': it types, and the keyboard stays open. Then tap the back button: the keyboard closes."""
    assert _opened(camera) == 1
    before_text = _state(camera)['text']
    x0, y0, x1, y1 = _key_box(camera, _character(camera, 'a'))
    camera.tap_screen(round((x0 + x1) / 2), round((y0 + y1) / 2))
    camera.wait_until(lambda: _state(camera)['text'] != before_text, 'the key to type its character')
    state = _state(camera)
    assert state['text'] == before_text + 'a' and state['opened'] == 1, (state['text'], state['opened'])
    _press_key(camera, _kind(camera, KEY_DELETE), before_text)
    x0, y0, x1, y1 = _back_box(camera)
    camera.tap_screen(round((x0 + x1) / 2), round((y0 + y1) / 2))
    camera.wait_until(lambda: _opened(camera) == 0, 'the back button to close the keyboard')
    assert camera.focal_health().error == 0


def _touch_record(camera):
    """Stock's touch record: tap counter, last x and last y."""
    base = camera.catalog.data['observation']['touch_record']
    return camera.read(base, 1)[0], camera.u32(base + 4), camera.u32(base + 8)


def _touch_keys(camera):
    """With the keyboard open, tap a key on the touch screen: stock's touch task reads the tap, the key's character
    appears, and stock's gesture recognizer sees nothing of the tap, so it starts no touch AF or touch shot underneath
    (its touch record and the UI mode word and menu flag stay as they were).
    The tap enters through the touch chip on I2C bus 2, so the same path as the camera carries it."""
    assert _opened(camera) == 1
    before_text = _state(camera)['text']
    index = _character(camera, 'w')
    x0, y0, x1, y1 = _key_box(camera, index)
    point = (round((x0 + x1) / 2), round((y0 + y1) / 2))
    mode = (camera.ui_word(), camera.menu_open())
    taps = _touch_record(camera)[0]
    camera.tap_screen(*point)
    camera.wait_until(lambda: _state(camera)['text'] != before_text, 'the key to type its character')
    state = _state(camera)
    assert state['text'] == before_text + 'w', (point, _touch_record(camera), state['text'])
    assert _touch_record(camera)[0] == taps, ('stock saw a tap the keyboard took', _touch_record(camera))
    assert (camera.ui_word(), camera.menu_open()) == mode, ('a touch AF or touch shot changed the UI', mode, camera.state())
    assert camera.focal_health().error == 0
    _press_key(camera, _kind(camera, KEY_DELETE), before_text)


@needs_capability('touchscreen')
@walkthrough('Type in the text keyboard on the X-T3', role='test')
def text_keyboard(camera, guide):
    if why := camera.unsupported('touch'):
        raise NotImplementedError(why)
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'SAVE DATA SET-UP')
    nav.enter_group(camera, 'COPYRIGHT INFO')
    nav.goto_row(camera, ROW)
    depth = nav.state(camera).depth
    with guide.step(f'Choose SET UP > SAVE DATA SET-UP > COPYRIGHT INFO > {ROW}'):
        pass
    camera.press('menu_ok', until=lambda: _opened(camera) == 1, description='the keyboard to open')
    first = _state(camera)['text']
    with guide.step(f'Press MENU/OK to open the keyboard on {ROW}'):
        pass
    assert camera.focal_health().error == 0

    base = first
    _press_key(camera, _character(camera, 'q'), base + 'q')
    _press_key(camera, _character(camera, 'z'), base + 'qz')
    with guide.step('Choose two keys'):
        pass
    _press_key(camera, _kind(camera, KEY_DELETE), base + 'q')
    with guide.step('Choose the delete key'):
        pass

    _focus(camera, _kind(camera, KEY_RETURN))
    _press(camera, 'menu_ok', lambda: _opened(camera) == 0, 'the keyboard to close')
    assert nav.page_open(camera) and nav.state(camera).depth == depth, nav.state(camera)
    assert dict(nav.window(camera)).get(ROW) is not None, nav.window(camera)
    with guide.step('Choose the return key to keep the text'):
        pass

    camera.press('menu_ok', until=lambda: _opened(camera) == 1, description='the keyboard to open again')
    reread = _state(camera)['text']  # read back through setp_get_string
    assert reread == base + 'q', f'reopened with {reread!r}, first opened with {base!r}'
    with guide.step('Open the keyboard again'):
        pass
    _touch_keys(camera)
    with guide.step('Tap a key on the touch screen'):
        pass
    _touch_back(camera)
    with guide.step('Tap the back button to close the keyboard'):
        pass
    assert nav.page_open(camera) and nav.state(camera).depth == depth
    assert camera.focal_health().error == 0
    nav.leave_group(camera)
    nav.leave_group(camera)
    nav.close_page(camera)

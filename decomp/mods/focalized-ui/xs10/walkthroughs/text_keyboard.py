"""X-S10 3.11: the text keyboard over the Focal menu, driven by the focus lever, MENU/OK and DISP/BACK.

- SET UP > SAVE DATA SET-UP > EDIT FILE NAME. DISP/BACK pressed as soon as the keyboard opens, before it has
  drawn, closes it and the page goes on: at the boot dial position (AUTO) stock's `ui` queue is full then, and
  the frame step's post that stock refuses is sent again (lib/menu/xpp/post.c) where it used to end the Focal
  runtime. Then a typed name is stored as stock's own keyboard stores it.
- SET UP > SAVE DATA SET-UP > COPYRIGHT INFO > ENTER AUTHOR'S INFO: the same keyboard on a free text field.

The expected bytes are what stock's own keyboard stored for the same typed names (stock boot, no mods, the same
emulator and settings, 2026-12-22; read from stock's live settings bank before and after its SET key):
AdobeRGB, ABC: bank +0x4b5..0x4b7 became `ABC` and +0x4b4 stayed as it was. Stock edits three characters and
keeps the first stored byte (its SET step 0x020f6084 reads the stored string and writes its first byte in front
of the typed ones); on a camera that byte is the `_` of `_DSF`. sRGB, BCDE: bank +0x4b8..0x4bb became `BCDE`.
AUTHOR, ab: bank +0x73d and +0x73e became `ab`.
The emulator's settings hold empty names (zero bytes, in the stock boot too), which no keyboard can type back,
so the guides leave what they typed."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.text_entry import published_keyboard as _state  # the one reader of FM_TextEntryState

from emulator.viewer.xs10_311 import focal_nav as nav

SET_UP = 'SET UP'
KEY_DELETE, KEY_RETURN = 'delete', 'return'
# Stock's live settings bank (0x01b60504): UI_SETP_FILE_NAME_ADOBERGB (0x741), four bytes at +0x4b4, then
# UI_SETP_FILE_NAME_SRGB (0x742), four bytes; UI_SETP_ARTIST (0x4e4) from +0x73d. The offsets are where stock's
# own keyboard changed the bank in the stock run above.
BANK = 0x01b60504
ADOBE_RGB, AUTHOR = BANK + 0x4b4, BANK + 0x73d


def _press(camera, control, until, description):
    """Press `control` until `until` holds. The page lays the keyboard out on the UI task the first time it
    opens, and a press that lands meanwhile is not read, so it is pressed again."""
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


def _kind(camera, kind):
    return next(i for i, key in enumerate(_state(camera)['keys']) if key['kind'] == kind)


def _character(camera, character):
    return next(i for i, key in enumerate(_state(camera)['keys']) if key['character'] == character)


def _type(camera, text):
    """Delete what the keyboard opened with, then type `text` key by key."""
    shown = _state(camera)['text']
    while shown:
        shown = shown[:-1]
        _press_key(camera, _kind(camera, KEY_DELETE), shown)
    for character in text:
        shown += character
        _press_key(camera, _character(camera, character), shown)


def _open(camera, row):
    nav.goto_row(camera, row)
    _press(camera, 'menu_ok', lambda: _opened(camera) == 1, f'the keyboard on {row}')
    camera.wait_until(lambda: camera.page_kind() == 'keyboard', 'the keyboard page')


def _confirm(camera, depth):
    """The return key keeps the text: the keyboard closes on the list it opened over."""
    _focus(camera, _kind(camera, KEY_RETURN))
    _press(camera, 'menu_ok', lambda: _opened(camera) == 0, 'the keyboard to close')
    assert nav.page_open(camera) and nav.state(camera).depth == depth, nav.state(camera)
    assert camera.focal_health().error == 0, camera.focal_health()


def _save_data(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'SAVE DATA SET-UP')


def _leave(camera):
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)


@walkthrough('Type file name prefixes in the text keyboard on the X-S10', role='test')
def file_names(camera, guide):
    _save_data(camera)
    nav.enter_group(camera, 'EDIT FILE NAME')
    depth = nav.state(camera).depth
    names = lambda: bytes(camera.read(ADOBE_RGB, 8))
    before = names()

    # BACK as soon as the keyboard reports open, before it has drawn: it closes and the page goes on.
    nav.goto_row(camera, 'AdobeRGB')
    _press(camera, 'menu_ok', lambda: _opened(camera) == 1, 'the keyboard on AdobeRGB')
    _press(camera, 'back', lambda: _opened(camera) == 0, 'the keyboard to close')
    with guide.step('Choose EDIT FILE NAME > AdobeRGB and press DISP/BACK at once'):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()
    assert nav.page_open(camera) and nav.state(camera).depth == depth, nav.state(camera)
    assert names() == before, (before, names())

    _open(camera, 'AdobeRGB')
    with guide.step('Press MENU/OK on AdobeRGB to open the keyboard'):
        pass
    _type(camera, 'abc')
    with guide.step('Type three letters'):
        pass
    _confirm(camera, depth)
    with guide.step('Choose the return key to keep the name'):
        pass
    # Stock keeps the first stored byte (the "_" of an AdobeRGB name) and stores the letters in capitals.
    assert names() == before[:1] + b'ABC' + before[4:], (before, names())
    _open(camera, 'AdobeRGB')
    assert _state(camera)['text'] == 'ABC', _state(camera)['text']
    _press(camera, 'back', lambda: _opened(camera) == 0, 'the keyboard to close')
    assert names() == before[:1] + b'ABC' + before[4:], (before, names())

    _open(camera, 'sRGB')
    _type(camera, 'bcde')
    with guide.step('Type four letters on sRGB'):
        pass
    _confirm(camera, depth)
    assert names() == before[:1] + b'ABC' + b'BCDE', (before, names())
    with guide.step('Choose the return key to keep the name'):
        pass
    assert camera.focal_health().error == 0, camera.focal_health()
    _leave(camera)


@walkthrough("Type the author's name in the text keyboard on the X-S10", role='test')
def author(camera, guide):
    _save_data(camera)
    nav.enter_group(camera, 'COPYRIGHT INFO')
    depth = nav.state(camera).depth
    row = "ENTER AUTHOR'S INFO"
    _open(camera, row)
    with guide.step(f'Choose COPYRIGHT INFO > {row}'):
        pass
    _type(camera, 'ab')
    with guide.step('Type two letters'):
        pass
    _confirm(camera, depth)
    with guide.step('Choose the return key to keep the text'):
        pass
    stored = bytes(camera.read(AUTHOR, 3))
    assert stored == b'ab\0', stored
    _open(camera, row)
    assert _state(camera)['text'] == 'ab', _state(camera)['text']
    _press(camera, 'back', lambda: _opened(camera) == 0, 'the keyboard to close')
    assert camera.focal_health().error == 0, camera.focal_health()
    _leave(camera)

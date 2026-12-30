"""X-S10 3.11: with CUSTOM SETTINGS BKT ON, one press of a FILM SIMULATION BKT saves three JPEGs, each developed
with its custom setting.

The rows sit in SHOOTING SETTING after FILM SIMULATION BKT: CUSTOM SETTINGS BKT (OFF / ON) and CUSTOM BKT FRAME 2
and 3 (---, C1..C4). The bracket itself is stock's drive choice, the DRIVE button's BKT row at FILM SIMULATION BKT.

The guide gives the mode dial's positions different settings through the camera's own menu: M Velvia with COLOR +2,
HIGHLIGHTS +1 and COLOR CHROME EFFECT WEAK, C1 ASTIA with COLOR +4, C2 CLASSIC CHROME. None of the three is the film
stock's bracket gives the same frame (PROVIA, Velvia, ASTIA), so a frame that took stock's film fails the check. It
reads the four settings from each saved JPEG's MakerNote, written by stock's EXIF writer from the frame's own record:
FilmMode (0x1401), Saturation (0x1003), HighlightTone (0x1041) and ColorChromeEffect (0x1048).

- **OFF** is stock: one press saves PROVIA, Velvia, ASTIA, and no frame is developed with a custom setting.
- **ON**, frames 2 and 3 at C1 and C2: one press saves the shot's own settings (M's), then C1's, then C2's. Three
  presses in a row save the same.
- **Frame 3 at ---** develops with the shot's own settings.
- **After it** the drive goes back to STILL IMAGE and one press saves one Velvia photo, with the bracket still ON
  in the menu; stock's UI has no request open (`ui_outstanding_requests`) and the menu opens and closes.

menu.py walks the rows' options."""
from importlib import import_module
from io import BytesIO
import struct

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built
from tools.walkthroughs.fixtures import still_capture_inputs

from emulator.viewer.xt4_212.stock_menu import StockMenu

from .xs10_rows import CHOICE, FRAME2, FRAME3, IMAGE_QUALITY, SHOOTING, choose, close, held, nav, open_tab

keep = import_module('decomp.mods.film-sims.walkthroughs.focal-keypad.keep')

# FILM SIMULATION picker keys (rows of setp_conv_tables[0x446]), the code a setting stores for the film and the
# MakerNote's.
PROVIA, ASTIA, VELVIA, CLASSIC_CHROME = 0x00, 0x01, 0x03, 0x0e
STORED = {PROVIA: 1, ASTIA: 2, VELVIA: 4, CLASSIC_CHROME: 15}
NAMES = {PROVIA: 'PROVIA', ASTIA: 'ASTIA', VELVIA: 'Velvia', CLASSIC_CHROME: 'CLASSIC CHROME'}
FILM_MODE = {PROVIA: 0x000, ASTIA: 0x120, VELVIA: 0x200, CLASSIC_CHROME: 0x600}
TAG_SATURATION, TAG_FILM_MODE, TAG_HIGHLIGHT, TAG_COLOR_CHROME = 0x1003, 0x1401, 0x1041, 0x1048
COLOR_0, COLOR_2, COLOR_4 = 0x000, 0x100, 0x0e0  # MakerNote Saturation of COLOR 0, +2 and +4
HIGHLIGHTS_1, CHROME_WEAK = -16, 32             # HighlightTone of HIGHLIGHTS +1, ColorChromeEffect of WEAK; 0 is 0, OFF
TONE_BYTES = 0x300, 0x10                        # the settings store around the tone curve's values
# What a frame's JPEG says: film, COLOR, HIGHLIGHTS, COLOR CHROME EFFECT.
AT_M = COLOR_2, HIGHLIGHTS_1, CHROME_WEAK
STOCK_FILMS = (PROVIA, VELVIA, ASTIA)           # the three FILM SIMULATION BKT choices a new settings store holds
# The settings store's film byte of the P, S, A and M dial positions, and of C1..C4.
M_FILM, C_FILM, C_BYTES = 0x2e9, 0x8e71, 0x1fc

SHOOTING_STATE_DRIVE = 0x01b880a4               # the UI's shooting state, the byte still_record_setup's request takes
STILL_DRIVE, FILM_BKT_DRIVE = 0, 6
STILL_ROW, BKT_ROW = 0x01500770, 0x015008a8     # the drive popup's option tables of its STILL IMAGE and BKT rows
FILM_BKT = 1                                    # the BKT row's options: AE, FILM SIMULATION, DYNAMIC RANGE, FOCUS
DRIVE_ROWS = 9
DRIVE_BUTTON = 'drive_delete_button'            # targets/xs10-311.json delete_control


def _probe(camera):
    """bracket.c's counters: film stores, frames developed with the plan, the last such frame, its setting + 1."""
    return struct.unpack('<4I', camera.read(camera.mod_address('FM_Development_bracketProbe'), 16))


def _requests(camera):
    """Stock's UI request words: a set bit is a request nobody has answered yet."""
    address = int(camera.target['symbols']['ui_outstanding_requests'], 16)
    return struct.unpack('<2I', camera.read(address, 8))


def _drive(camera):
    return camera.read(SHOOTING_STATE_DRIVE, 1)[0]


def _film(camera, guide, position, key, byte):
    """FILM SIMULATION at a mode dial position, through the camera's menu."""
    with guide.step(f'Turn the mode dial to {position} and choose FILM SIMULATION {NAMES[key]}'):
        if camera.control_position('mode_dial') != position:
            camera.set_mode_dial(position)
        open_tab(camera, IMAGE_QUALITY)
        nav.open_picker(camera, 'FILM SIMULATION')
        keep._focus(camera, key)
        camera.press('menu_ok', until=lambda: nav.state(camera).picker == 0, description='the film chosen')
        camera.wait_until(lambda: keep._store(camera, byte) == STORED[key], f'{position} to hold {NAMES[key]}')


def _color(camera, guide, step):
    """COLOR on the open Focal page, by the number its choice shows."""
    opened = nav.open_picker(camera, 'COLOR')
    for _ in range(opened.choices):
        label = nav.choice_label(camera)
        if int(label.replace('\u00b1', '').replace(' ', '')) == step:
            break
        nav.move_choice(camera, (nav.state(camera).choice + 1) % opened.choices)
    else:
        raise AssertionError(f'COLOR lists no {step}')
    with guide.step(f'Set COLOR to {label}'):
        nav.apply_choice(camera, nav.state(camera).choice)
    nav.wait_row_shows(camera, 'COLOR', label)


def _tone_and_chrome(camera, guide):
    """HIGHLIGHTS +1 and COLOR CHROME EFFECT WEAK on the open Focal page."""
    editor = lambda: struct.unpack('<II', camera.read(camera.focalized_ui_menu.tone_curve_address, 8))
    store = lambda: [keep._store(camera, TONE_BYTES[0] + n) for n in range(TONE_BYTES[1])]
    with guide.step('Set HIGHLIGHTS to +1 on the TONE CURVE row'):
        nav.goto_row(camera, 'TONE CURVE')
        camera.press('menu_ok', until=lambda: editor() == (1, 0), description='the tone curve editor on HIGHLIGHTS')
        for _ in range(2):                      # a half step each
            before = store()
            camera.press('up', until=lambda before=before: store() != before, description='the next HIGHLIGHTS value')
        camera.press('menu_ok', until=lambda: editor()[0] == 0, description='MENU/OK to keep the values')
        nav.wait_row_shows(camera, 'TONE CURVE', 'H+1 S0')
    opened = nav.open_picker(camera, 'COLOR CHROME EFFECT')
    for _ in range(opened.choices):
        if nav.choice_label(camera) == 'WEAK':
            break
        nav.move_choice(camera, (nav.state(camera).choice + 1) % opened.choices)
    else:
        raise AssertionError('COLOR CHROME EFFECT lists no WEAK')
    with guide.step('Set COLOR CHROME EFFECT to WEAK'):
        nav.apply_choice(camera, nav.state(camera).choice)


def _choose_drive(camera, guide, text, table, drive, option=None):
    """The DRIVE button's popup: DOWN / UP to the row, RIGHT / LEFT to its option, MENU/OK."""
    menu = StockMenu(camera)
    with guide.step(f'Press DRIVE and choose {text}'):
        camera.set_input(DRIVE_BUTTON, 'pressed', edge=True)
        camera.set_input(DRIVE_BUTTON, 'released', edge=False)
        camera.wait_until(lambda: camera.menu_open() == 1, 'the drive popup to open', seconds=3)
        for _ in range(DRIVE_ROWS):
            here = menu.node()
            if here == table:
                break
            camera.press('down' if table == BKT_ROW else 'up', until=lambda here=here: menu.node() != here,
                         description='the next drive row')
        assert menu.node() == table, hex(menu.node())
        for _ in range(len(menu.keys(table))):
            here = menu.cursor()
            if option is None or here == option:
                break
            camera.press('right' if option > here else 'left', until=lambda here=here: menu.cursor() != here,
                         description='the next option')
        assert option is None or menu.cursor() == option, menu.cursor()
        camera.press('menu_ok', until=lambda: camera.menu_open() == 0, description='the drive to apply')
        camera.wait_until(lambda: _drive(camera) == drive, f'the drive to be {text}', seconds=5)


def _maker(payload):
    """{tag: value} of the MakerNote's single SHORT and SLONG entries."""
    with Image.open(BytesIO(payload)) as image:
        maker = image.getexif().get_ifd(0x8769).get(0x927c, b'')
    assert maker[:8] == b'FUJIFILM', 'the JPEG has no MakerNote'
    offset = struct.unpack_from('<I', maker, 8)[0]
    entries = (struct.unpack_from('<HHII', maker, offset + 2 + 12 * index)
               for index in range(struct.unpack_from('<H', maker, offset)[0]))
    return {tag: word & 0xffff if kind == 3 else word - ((word & 1 << 31) << 1)
            for tag, kind, length, word in entries if kind in (3, 9) and length == 1}


def _shoot(camera, guide, text, frames, planned):
    """One press: a JPEG for each of `frames` ((film, COLOR, HIGHLIGHTS, COLOR CHROME EFFECT)), in file order."""
    with guide.step(text):
        before = _probe(camera)
        photo = camera.take_photo(expected_count=len(frames))
        makers = [_maker(camera.card_file(saved['path'])) for saved in photo['photos']]
        found = [tuple(maker[tag] for tag in (TAG_FILM_MODE, TAG_SATURATION, TAG_HIGHLIGHT, TAG_COLOR_CHROME))
                 for maker in makers]
        after = _probe(camera)
        print(f'CUSTOM SETTINGS BKT {text}: {[(hex(film), hex(color), *rest) for film, color, *rest in found]} '
              f'{before} {after}')
        assert found == [(FILM_MODE[film], *settings) for film, *settings in frames], (found, frames)
        assert after[1] - before[1] == planned, (before, after)


@needs_built('focalized-ui')
@still_capture_inputs
@walkthrough('One press develops three custom settings with CUSTOM SETTINGS BKT on the X-S10', role='test')
def custom_settings_bracket(camera, guide):
    camera.prepare_still_capture()
    idle = _requests(camera)
    # The FILM SIMULATION row does not open at M while the drive is FILM SIMULATION BKT, so the film comes first.
    _film(camera, guide, 'M', VELVIA, M_FILM)
    _color(camera, guide, 2)
    _tone_and_chrome(camera, guide)
    close(camera)
    _choose_drive(camera, guide, 'BKT > FILM SIMULATION BKT', BKT_ROW, FILM_BKT_DRIVE, FILM_BKT)
    assert held(camera, CHOICE) == 0, 'CUSTOM SETTINGS BKT starts OFF'
    _shoot(camera, guide, 'OFF: one press saves stock\'s three films', [(film, *AT_M) for film in STOCK_FILMS], 0)

    _film(camera, guide, 'C1', ASTIA, C_FILM)
    _color(camera, guide, 4)
    close(camera)
    _film(camera, guide, 'C2', CLASSIC_CHROME, C_FILM + C_BYTES)
    close(camera)
    with guide.step('Turn the mode dial back to M: the drive is still FILM SIMULATION BKT'):
        camera.set_mode_dial('M')
        camera.wait_until(lambda: _drive(camera) == FILM_BKT_DRIVE and camera._drawn(), 'M\'s settings', seconds=5)
    assert [keep._store(camera, C_FILM + C_BYTES * slot) for slot in (0, 1)] == [STORED[ASTIA], STORED[CLASSIC_CHROME]]
    choose(camera, guide, {CHOICE: 1, FRAME2: 1, FRAME3: 2})
    shot, c1, c2 = (VELVIA, *AT_M), (ASTIA, COLOR_4, 0, 0), (CLASSIC_CHROME, COLOR_0, 0, 0)
    for turn in ('first', 'second', 'third'):
        _shoot(camera, guide, f'ON: the {turn} press saves the shot\'s settings, C1 and C2', (shot, c1, c2), 3)
    choose(camera, guide, {FRAME3: 0})
    _shoot(camera, guide, 'Frame 3 at ---: it keeps the shot\'s settings', (shot, c1, shot), 3)

    _choose_drive(camera, guide, 'STILL IMAGE', STILL_ROW, STILL_DRIVE)
    _shoot(camera, guide, 'STILL IMAGE: one press saves one photo', (shot,), 0)
    with guide.step('No request is open and the menu opens'):
        camera.wait_until(lambda: _requests(camera) == idle, 'stock\'s UI requests to be answered', seconds=10)
        open_tab(camera, SHOOTING)
        close(camera)

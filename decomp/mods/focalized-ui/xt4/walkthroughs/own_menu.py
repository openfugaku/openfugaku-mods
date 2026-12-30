"""X-T4 2.12: the mods' pages in the camera's own shooting menu open, go back and let the menu close.

EDIT/SAVE CUSTOM SETTING is stock's screen. DISP/BACK leaves it into the camera's own I.Q. list, not into the Focal
page. That list holds FILM EFFECTS, which opens a page of its own. Those pages used to carry the screen number of
stock's SAVE DATA SETTING page (0x89, SET UP): DISP/BACK or a half-press on one of them closed the menu for stock's
code while the page stayed on the LCD and the camera stopped answering (#5359). They carry a shooting-menu number now
(XPP_REC_PAGE_INDEX = 0x77, MOUNT ADAPTOR SETTING, lib/menu/xpp README)."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

OK, IQ_LIST, IQ = 'menu_ok', 0x01516fa0, 0
REC_PAGE = 0x77    # the screen number of stock's own page under this list, MOUNT ADAPTOR SETTING
ROWS = ('FILM EFFECTS',)
SECOND = 54_000_000


def wait(camera, seconds):
    end = camera.board.virtual_ticks + int(seconds * SECOND)
    camera.wait_until(lambda: camera.board.virtual_ticks >= end, 'time to pass', seconds=seconds + 5,
                      instruction_limit=int((seconds + 5) * 24 * SECOND))


def press(camera, name, label, settle=.8):
    camera.press(name, until=False, description=label)
    wait(camera, settle)


def node(camera):
    return camera.u32(camera.catalog.data['observation']['menu_node'])


def index(camera, table):
    return struct.unpack('<H', camera.read(table, 2))[0]


def picture(camera):
    return bytes(camera._frame['rgba'])


def _handed_over(camera):
    return not nav.page_open(camera) and not nav.local_int(camera, 'handoff_active')


def pages(camera):
    """The tables of the mods' pages (32 bytes each, the last word their id, which counts up from the first)."""
    base = camera.mod_address('xpp_menu_pages')
    first, found = camera.u32(base + 28), {}
    while first and camera.u32(base + 32 * len(found) + 28) == first + len(found):
        found[base + 32 * len(found)] = len(found)
    assert found, 'no page of the mods'
    return found


def to_row(camera, key):
    keys = [row['key'] for row in camera.menu_table(IQ_LIST)]
    for _ in range(len(keys)):
        at = camera.cursor_row()
        if keys[at] == key:
            return
        press(camera, 'down' if at < keys.index(key) else 'up', 'the cursor to the row', .4)
    raise AssertionError(f'the cursor is on row {camera.cursor_row()}, not on key {key:#x}')


def in_list(camera, where):
    assert camera.menu_open() and node(camera) == IQ_LIST, f'{where}: open {camera.menu_open()}, table {node(camera):#x}'


def shoots_again(camera, menu, where):
    """The menu closed and the camera answers: `menu`, the last picture of the menu, is gone, and MENU/OK opens the
    Focal menu. menu_open alone proves nothing: it is 0 in the frozen camera too, with the mods' page on the LCD."""
    assert not camera.menu_open(), f'{where}: the menu is still open'
    assert picture(camera) != menu, f'{where}: the menu is still on the LCD'
    nav.open_page(camera)
    camera.press('back', until=False, description='close the Focal menu')
    camera.wait_until(lambda: not nav.page_open(camera), 'the Focal menu to close', seconds=5)
    assert camera.focal_health().error == 0, camera.focal_health()


def own_menu(camera):
    """The camera's own I.Q. list, the way a photographer gets there: DISP/BACK out of EDIT/SAVE CUSTOM SETTING."""
    nav.open_page(camera)
    nav.rail_to(camera, IQ)
    labels = nav.row_labels(camera)
    nav.goto_index(camera, next(i for i, label in enumerate(labels) if label.startswith('EDIT/SAVE')))
    camera.press('menu_ok', until=lambda: _handed_over(camera) and camera.menu_open(),
                 description="stock's EDIT/SAVE CUSTOM SETTING")
    wait(camera, 1)
    press(camera, 'back', "to the camera's own menu", 1.2)
    in_list(camera, 'after DISP/BACK')
    return labels


def row_keys(camera, labels):
    rows = camera.menu_table(IQ_LIST)
    assert len(rows) == len(labels), (len(rows), len(labels))
    return {label: rows[labels.index(label)]['key'] for label in ROWS}


@walkthrough("The mods' pages in the camera's own menu open with the focus stick and MENU/OK, and the menu closes, on "
             'the X-T4', role='test')
def mod_pages(camera, guide):
    with guide.step("DISP/BACK out of EDIT/SAVE CUSTOM SETTING shows the camera's own I.Q. list"):
        keys = row_keys(camera, own_menu(camera))
        known = pages(camera)
    for label in ROWS:
        with guide.step(f'{label} opens the same page with the focus stick and with MENU/OK, and DISP/BACK shows the list'):
            to_row(camera, keys[label])
            opened = []
            for name in ('right', OK):
                press(camera, name, label)
                page = node(camera)
                assert page in known, f'{label} with {name}: table {page:#x} (screen {index(camera, page):#x}) is no page of the mods'
                assert index(camera, page) == REC_PAGE, f'{label}: screen {index(camera, page):#x}, not {REC_PAGE:#x}'
                opened.append(page)
                for at, row in enumerate(camera.menu_table(page)):
                    if row['child'] in known:
                        assert index(camera, row['child']) == REC_PAGE, (label, at)
                press(camera, OK, f'the first row of {label}')
                below = node(camera)
                assert below != page and index(camera, below) == REC_PAGE, f'{label}: its first row opened {below:#x}'
                press(camera, 'back', f'back to {label}')
                assert node(camera) == page, f'{label}: DISP/BACK from its first row went to {node(camera):#x}'
                press(camera, 'back', 'back to the list')
                in_list(camera, label)
            assert opened[0] == opened[1], [hex(page) for page in opened]
    with guide.step('DISP/BACK closes the menu, and the camera shoots again'):
        menu = picture(camera)
        press(camera, 'back', 'close the menu', 2.5)
        shoots_again(camera, menu, 'after DISP/BACK')


@walkthrough("Half-pressing the shutter button on a mod's page in the camera's own menu goes back to shooting, on the "
             'X-T4', role='test')
def half_press(camera, guide):
    with guide.step("Open FILM EFFECTS in the camera's own menu"):
        keys = row_keys(camera, own_menu(camera))
        to_row(camera, keys['FILM EFFECTS'])
        press(camera, OK, 'FILM EFFECTS')
        assert node(camera) in pages(camera), hex(node(camera))
    with guide.step('Half-press the shutter button'):
        menu = picture(camera)
        camera._half_press(True)
        wait(camera, 1.5)
        camera._half_press(False)
        wait(camera, 2.5)
        shoots_again(camera, menu, 'after the half-press')

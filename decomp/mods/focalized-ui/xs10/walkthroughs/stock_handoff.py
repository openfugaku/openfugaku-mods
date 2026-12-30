"""X-S10 3.11: what a hand-over to stock's menu leaves on the LCD.

MENU/OK on a Focal row stock runs closes the Focal page and types keys into stock's own menu under a loading ring
(focalized-ui/xt3_stock_handoff.c). Rows used here:
- SET UP > CONNECTION SETTING > PC AUTO SAVE > its first row: an ordinary list of stock's. The walk goes through SET
  UP, where stock's menu shuts for a while;
- IMAGE QUALITY SETTING > WHITE BALANCE, which opens stock's own list. From there stock's keys go on to CUSTOM 1 to
  3, whose screens leave stock's menu state as it was, and to COLOR TEMPERATURE, a list of its own.

A camera kept the ring over an open list until the next key (2026-12-23; `_handoff.py` has the why, and how a guide
makes a card with that fault show it here). `list_shown` reads the LCD picture after the hand-over: stock's list,
pixel for pixel what stock draws when its own keys move the cursor away and back.

Camera time is read from the board's timer ticks (fujimod/catalog/soc/xp4/soc.json: 54 MHz), the clock the walk's
100 ms reads run on."""
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from . import stock_heap as heap

UI_SETP_PC_AUTO_SAVE_SETTING = 0x1d1    # the setting of stock's PC AUTO SAVE SETTING list
UI_SETP_WB = 0x3c5                      # the setting of stock's WHITE BALANCE list
WB_CUSTOM = {'CUSTOM 1': 3, 'CUSTOM 2': 4, 'CUSTOM 3': 5}   # its rows with a measuring screen, from 0
WB_COLOR_TEMPERATURE = 6
LATE_SECONDS = 0.6                      # how late stock answers its menu's request in `late_answer` (forced)
FIRST_KEY_SECONDS = 0.09                # and how long a request made just before the first typed key is open (forced)


def stock_setting(camera):
    """The setting of stock's open menu table (header: u16 index, u8 kind, u8 flags, u16 property), or None."""
    table = camera.u32(camera.catalog.data['observation']['menu_node'])
    return struct.unpack('<H', camera.read(table + 4, 2))[0] if table else None


def stock_shows(camera, setting):
    """The hand-over is over, and stock's menu is open on the table of `setting`."""
    return (not nav.page_open(camera) and camera.menu_open() and not handoff.active(camera)
            and stock_setting(camera) == setting)


leave_stock = handoff.leave_stock


def to_pc_auto_save(camera):
    """The focus on the first row of SET UP > CONNECTION SETTING > PC AUTO SAVE."""
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'CONNECTION SETTING')
    groups = [label for label in nav.row_labels(camera) if label.startswith('PC AUTO SAVE')]
    assert len(groups) == 1, groups
    nav.enter_group(camera, groups[0])
    nav.goto_index(camera, 0)


@walkthrough("MENU/OK on a row stock runs leaves stock's list on the LCD, not the loading ring, on the X-S10",
             role='test')
def list_shown(camera, guide):
    camera.set_mode_dial('A')
    to_pc_auto_save(camera)
    up = lambda: stock_shows(camera, UI_SETP_PC_AUTO_SAVE_SETTING)
    took = handoff.press_ok(camera, up, "stock's PC AUTO SAVE SETTING list")
    with guide.step(f"MENU/OK on PC AUTO SAVE's first row ({took:.1f} s to the list): stock's list on the LCD"):
        pass
    assert took < 4, took    # a typed key stock drops is typed again 4 s later
    # The picture is stock's list: what stock draws itself when its keys move the cursor away and back.
    shown = handoff.picture(camera)
    camera.press('down', until=False, description='DOWN in the list')
    assert handoff.picture(camera) != shown
    camera.press('up', until=False, description='UP in the list')
    assert handoff.picture(camera) == shown, 'the LCD after the hand-over was not what stock draws for its list'
    leave_stock(camera)
    # The row a second time.
    to_pc_auto_save(camera)
    handoff.press_ok(camera, up, "stock's PC AUTO SAVE SETTING list")
    with guide.step("MENU/OK on the row again: stock's list on the LCD"):
        pass
    leave_stock(camera)


def _to_white_balance(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))
    nav.goto_row(camera, 'WHITE BALANCE')


def _differing(a, b):
    """How many pixels of two RGBA pictures differ."""
    return sum(a[at:at + 4] != b[at:at + 4] for at in range(0, len(a), 4))


def _same_picture(a, b):
    """Stock's list lies over live view: up to 1 % of the pixels may differ."""
    return _differing(a, b) * 100 < len(a) // 4


def _wb_row(camera):
    """The row under the cursor of stock's WHITE BALANCE list, None while another table is open. A measuring screen
    leaves the list the open table and its cursor on the row."""
    return camera._menu_place()[1] if stock_shows(camera, UI_SETP_WB) else None


def to_white_balance_list(camera):
    """MENU/OK on WHITE BALANCE: stock's list. Returns the camera seconds that took and the LCD picture."""
    _to_white_balance(camera)
    took = handoff.press_ok(camera, lambda: stock_shows(camera, UI_SETP_WB), "stock's WHITE BALANCE list")
    assert took < 4, took    # a typed key stock drops is typed again 4 s later
    return took, handoff.picture(camera)


def open_custom_row(camera, row):
    """In stock's open list: its cursor on `row` (CUSTOM 1 to 3), then MENU/OK, which opens the measuring screen.
    Returns the picture of that screen and the bytes left in stock's heap."""
    camera._menu_cursor(WB_CUSTOM[row], row)
    before = handoff.picture(camera)
    left = heap.opens_a_large_screen(camera, 'EXE_M')
    screen = handoff.picture(camera)
    assert not _same_picture(screen, before), f"MENU/OK on {row}: stock's list is still on the LCD"
    return screen, left


def leave_custom_row(camera, row):
    """BACK leaves the measuring screen for the list. With no such screen up it would have left the list."""
    camera.press('back', until=False, description='BACK')
    assert _wb_row(camera) == WB_CUSTOM[row], (
        f'BACK did not lead from the screen of {row} to the list: {camera.state()}')


@walkthrough("MENU/OK on WHITE BALANCE opens stock's list, and CUSTOM 1 to 3 and COLOR TEMPERATURE open from it, on "
             "the X-S10", role='test')
def white_balance(camera, guide):
    """The way to a custom white balance on the Focal page. The measuring screen of CUSTOM 1 to 3 has 425 boxes, which
    stock allocates from its own heap (stock_heap.py): a camera hung there while the mods held most of that heap
    (CUSTOM 1, 2026-12-23). HALATION is on, because it needs the still passes' effect arena. Each row is reached by a
    hand-over of its own, so the list also opens with its cursor on a CUSTOM row."""
    heap._halation_on(camera)
    screens = {}

    def check(row, screen, left):
        screens[row] = screen
        same = [other for other in screens if other != row and screens[other] == screens[row]]
        assert not same, f'{row} shows the screen of {same}'
        assert left >= heap.ROOM, f"{row}: {left} bytes left in stock's heap, {heap.ROOM} wanted"
        with guide.step(f"MENU/OK on {row} in stock's list: stock's screen for it, {left:,} bytes left in its heap"):
            pass

    took, shown = to_white_balance_list(camera)
    with guide.step(f"MENU/OK on WHITE BALANCE ({took:.1f} s to the list): stock's list on the LCD"):
        pass
    # The picture is stock's list: what stock draws itself when its keys move the cursor away and back.
    first = _wb_row(camera)
    camera._menu_cursor(first + 1, 'the row below')
    assert not _same_picture(handoff.picture(camera), shown), 'the picture did not change with the cursor'
    camera._menu_cursor(first, 'the first row')
    assert _same_picture(handoff.picture(camera), shown), 'the LCD after the hand-over was not what stock draws'
    for row in WB_CUSTOM:
        if not camera.menu_open():
            to_white_balance_list(camera)
        check(row, *open_custom_row(camera, row))
        camera.press('down', until=False, description="DOWN on stock's screen")
        assert handoff.picture(camera) != screens[row], f'{row}: the picture did not change after a key'
        leave_custom_row(camera, row)
        leave_stock(camera)
    to_white_balance_list(camera)
    camera._menu_cursor(WB_COLOR_TEMPERATURE, 'COLOR TEMPERATURE')
    before = handoff.picture(camera)
    camera.press('menu_ok', until=lambda: stock_setting(camera) not in (UI_SETP_WB, None),
                 description="stock's COLOR TEMPERATURE list")
    handoff.run(camera, 2.0)
    screen = handoff.picture(camera)
    assert not _same_picture(screen, before), "MENU/OK on COLOR TEMPERATURE: stock's list is still on the LCD"
    check('COLOR TEMPERATURE', screen, heap.HEAP_LIMIT - camera.word(heap.HEAP_END))
    camera.press('down', until=False, description="DOWN on stock's screen")
    assert handoff.picture(camera) != screens['COLOR TEMPERATURE'], 'the picture did not change after a key'
    camera.press('up', until=False, description="UP on stock's screen")
    assert _same_picture(handoff.picture(camera), screens['COLOR TEMPERATURE']), 'UP did not bring the picture back'
    leave_stock(camera)


@walkthrough("MENU/OK on WHITE BALANCE opens stock's list when stock answers its menu's request late, on the X-S10",
             role='test')
def late_answer(camera, guide):
    """At a still position WHITE BALANCE is two typed keys: MENU/OK opens stock's menu on the I.Q. page with the row
    highlighted, and the row's own MENU/OK follows. Opening the menu makes a request of stock's UI task, and stock
    drops a key while one is outstanding. A camera answered it later than this emulator does (80 ms): the row's
    MENU/OK, typed 200 ms after the menu opened, was dropped, and the hand-over ended on stock's menu page, not on
    the list (2026-12-23; `_handoff.LateAnswers` forces that answer time here). The last MENU/OK is the one key that
    is never typed again, so it must wait for stock's answer.

    The first MENU/OK can meet a request too, one stock makes after the hand-over looked for one: it was dropped, and
    the list came 4 s later (a camera, 2026-12-26; `_handoff.RequestBeforeKey`)."""
    typed = lambda: camera.word(camera.mod_address('xpp_menu_injected_keys'))       # a press and a release each
    on_list = lambda: stock_shows(camera, UI_SETP_WB)
    camera.set_mode_dial('P')
    # Stock answering in its own time here: the list, and the picture to compare with.
    _to_white_balance(camera)
    quick = handoff.press_ok(camera, on_list, "stock's WHITE BALANCE list")
    shown = handoff.picture(camera)
    with guide.step(f"MENU/OK on WHITE BALANCE ({quick:.1f} s to the list): stock's list on the LCD"):
        pass
    leave_stock(camera)
    # The answer LATE_SECONDS late.
    _to_white_balance(camera)
    late, before = handoff.LateAnswers(camera, LATE_SECONDS, camera.menu_open), typed()
    took = handoff.press_ok(camera, on_list, "stock's WHITE BALANCE list with stock answering late", each=late)
    with guide.step(f"The same with stock answering {LATE_SECONDS} s late ({took:.1f} s to the list): stock's list on "
                    'the LCD'):
        pass
    assert late.held[0] | late.held[1], 'stock made no request when its menu opened: nothing was answered late'
    assert typed() - before == 4, f'{typed() - before} key events typed: the last key did not follow the late answer'
    assert LATE_SECONDS <= took < LATE_SECONDS + 1.5, took
    picture = handoff.picture(camera)
    assert _same_picture(picture, shown), f'{_differing(picture, shown)} pixels differ from the list drawn in time'
    leave_stock(camera)
    # A request made between the choice of the first MENU/OK and the key itself: the key goes back and comes again.
    _to_white_balance(camera)
    request, before = handoff.RequestBeforeKey(camera, FIRST_KEY_SECONDS), typed()
    took = handoff.press_ok(camera, on_list, "stock's WHITE BALANCE list with a request before the first key",
                            each=request, before_release=request.ask)
    with guide.step(f"The same with a request of stock's just before the first key ({took:.1f} s to the list): stock's "
                    'list on the LCD'):
        pass
    assert typed() - before == 4, f'{typed() - before} key events typed: a key of the hand-over was lost'
    assert took < quick + FIRST_KEY_SECONDS + 1, (took, quick)
    leave_stock(camera)

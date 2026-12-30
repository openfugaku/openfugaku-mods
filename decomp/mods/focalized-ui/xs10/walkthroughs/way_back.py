"""X-S10 3.11: DISP/BACK out of a stock screen the Focal menu opened leads back to the Focal menu, on the same row.

Before, it led into the camera's own menu: DISP/BACK shows stock's list with the row there, and the photographer had to
leave that menu and open the Focal one again at its first tab. Now the walk is undone under the loading ring
(focalized-ui/xt3_stock_handoff.c, the way back).

What each way is checked for (`back_to_the_row`):
- the Focal page is on the LCD, on the tab, page and row it was left on, at most `WAY_WITHIN` seconds later after the
  press than after MENU/OK on the shooting screen (`Way.opening`). Stock had its list and its shooting screen to draw
  before the page's first frame came, about 1 s here; this emulator's CPU is several times slower than the camera's;
- stock's list never reaches the LCD on the way (`Way.pictures`, compared with a picture of stock's list: its title);
- DISP/BACK never reaches the shooting screen, where it changes the display (`Way.displays`: how often stock's own
  action for it ran, and the shooting screen before and after).

FOCUS AREA is no screen of stock's menu (focus_area.py): MENU/OK keeps the frame and leads back, DISP/BACK moves the
frame to the centre and stays. Where DISP/BACK is not a step out of the row's screen it stays stock's, and so does
everything in the camera's own menu."""
import os
import struct
from pathlib import Path

from fujimod.walkthroughs import walkthrough

from decomp.mods.usb_webcam.walkthroughs.focal import _usb
from emulator.viewer.xe4_201.walkthrough import fitted_lens
from emulator.viewer.xs10_311 import focal_nav as nav

from . import _handoff as handoff
from . import focus_area
from . import focus_stick
from . import leave_shooting
from . import menu
from . import stock_handoff as stock
from . import stock_heap as heap
from . import stock_handoff_limit as limit

DISPLAY_ACTION = 0x01f692a8             # stock's action for DISP/BACK on the shooting screen (key machine, state 6)
TITLE = (0, 0, 720, 56)                 # a menu screen's title bar, which names the list
WAY_WITHIN = 1.3                        # camera seconds the way adds to the page's own opening
SET_UP_WITHIN = 3.5                     # from SET UP, whose menu takes stock's UI mode back first (about 3 s here)
IMAGE_QUALITY, FOCUS, SHOOTING, SET_UP = 'IMAGE QUALITY SETTING', 'AF/MF SETTING', 'SHOOTING SETTING', 'SET UP'
IQ_LIST = 0x0153dc78                    # stock's I.Q. list of the still menu
UI_SETP_CUSTOM_EDIT, UI_SETP_MONO_COLOR = 0xce, 0x458
# What stock's heap may hold more after four more rounds. On the shooting screen it read 1,084,136 to 1,084,192 bytes in
# 430 or 431 blocks after a way back (emulator, 2026-12-28). One small block kept a round is four blocks here.
KEPT_BYTES, KEPT_BLOCKS = 128, 2
FIRST_ROW = (0, 0, 0, 0)                # `place` of a menu opened by MENU/OK on the shooting screen


def title(picture):
    left, top, right, bottom = TITLE
    return b''.join(picture[4 * 720 * y + 4 * left:4 * 720 * y + 4 * right] for y in range(top, bottom))


def same_title(a, b):
    return stock._differing(title(a), title(b)) * 50 < len(title(a)) // 4


def in_list(camera, table=IQ_LIST):
    return bool(camera.menu_open()) and camera.u32(camera.catalog.data['observation']['menu_node']) == table


class Way:
    """What the LCD shows on the way, and what reaches the shooting screen."""

    def __init__(self, camera):
        self.camera, self.displays, self.pictures, self.kept = camera, 0, [], 0
        self.points = _usb.Points(camera)
        self.points.add({DISPLAY_ACTION: self._display})
        self.list = None
        self.opening = None

    def _display(self, cpu, core, pc):
        self.displays += 1

    def picture_of_stocks_list(self, tab, row):
        """The camera's own list, with the walk to `row` stopped there."""
        camera = self.camera
        to_row(camera, tab, row)
        handoff.stop_in_stock(camera, lambda: in_list(camera))
        self.list = handoff.picture(camera)
        handoff.leave_stock(camera)
        handoff.run(camera, 1)
        assert self.displays == 0, "DISP/BACK in stock's own menu changed the display"
        self.time_the_opening()

    def time_the_opening(self):
        """MENU/OK on the shooting screen: the seconds until the page is on the LCD, the middle of three."""
        camera, took = self.camera, []
        for _ in range(3):
            if nav.page_open(camera):
                nav.close_page(camera)
            handoff.run(camera, 2)
            self.begin()
            handoff.tap(camera, 'menu_ok', each=self.look)
            handoff.run(camera, 3, self.look)
            assert nav.page_open(camera), camera.state()
            took.append(self.finished())
        self.opening = sorted(took)[1]
        print('the page after MENU/OK on the shooting screen:', ', '.join(f'{at:.2f}' for at in took), 's', flush=True)

    def look(self):
        self.states.add(focus_area.keys_state(self.camera))
        shown = handoff.picture(self.camera)
        if not self.pictures or shown != self.pictures[-1][1]:
            self.pictures.append((handoff.seconds(self.camera, self.start), shown))

    def begin(self):
        self.pictures, self.states, self.start = [], set(), self.camera.board.virtual_ticks
        self.look()

    def keep(self, name):
        """The pictures of the last way, where PROBE_OUT names a folder (for a person to look at)."""
        if os.environ.get('PROBE_OUT'):
            from PIL import Image
            self.kept += 1
            for at, shown in self.pictures:
                Image.frombytes('RGBA', (720, 480), shown).convert('RGB').resize((360, 240)).save(
                    Path(os.environ['PROBE_OUT']) / f'way-{self.kept:02d}-{name}-{int(at * 1000):05d}.png')

    def seen_list(self):
        return [round(at, 2) for at, shown in self.pictures[1:] if same_title(shown, self.list)]

    def finished(self):
        """When the page as it is now was first on the LCD."""
        last = self.pictures[-1][1]
        return next(at for at, shown in self.pictures if stock._same_picture(shown, last))


def to_row(camera, tab, row, groups=()):
    if not nav.page_open(camera):
        nav.open_page(camera)
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.rail_to(camera, nav.tab_index(camera, tab))
    for group in groups:
        nav.enter_group(camera, group)
    for _ in range(nav.state(camera).rows):
        if nav.focused(camera)[0].startswith(row):
            return
        now = nav.state(camera)
        at, above = now.row, [name for name, _ in nav.window(camera)][:now.row - now.top]
        camera.press('up' if any(name.startswith(row) for name in above) else 'down',
                     until=lambda: nav.state(camera).row != at, description=f'the row {row}')
    raise AssertionError(f'no row {row}')


def place(camera):
    s = nav.state(camera)
    return s.tab, s.depth, s.rail, s.row, nav.focused(camera)[0]


def opens(camera, setting, description):
    return handoff.press_ok(camera, lambda: stock.stock_shows(camera, setting), description)


def back_to_the_row(camera, way, was, name, keys=('back',), gap=0.0, within=WAY_WITHIN, hold=0.08, then=None):
    """The keys, `gap` seconds apart, and what `then()` does; the seconds from the press of the first until the page is on the LCD again."""
    displays, opened, within = way.displays, handoff.ring_passes(camera), way.opening + within
    way.begin()
    for at, key in enumerate(keys):
        if at:
            handoff.run(camera, gap, way.look)
        handoff.tap(camera, key, hold, way.look)
    if then:
        then()
    handoff.until(camera, lambda: nav.page_open(camera) and nav.state(camera).window_count, within + 3,
                  f'{name}: the Focal page to come back', way.look)
    handoff.run(camera, 1.5, way.look)
    way.keep(name)
    took = way.finished()
    print(f'way back from {name}: {took:.2f} s, {len(way.pictures)} pictures, '
          f'ring in {handoff.ring_passes(camera) - opened}', flush=True)
    assert nav.page_open(camera), f'{name}: the Focal page has closed again'
    assert place(camera) == was, (name, was, place(camera))
    assert not way.seen_list(), f"{name}: stock's list was on the LCD at {way.seen_list()} s"
    assert way.displays == displays, f'{name}: DISP/BACK reached the shooting screen'
    assert not camera.menu_open() and not handoff.active(camera), camera.state()
    assert took < within, (name, took, within)
    assert camera.focal_health().error == 0, camera.focal_health()
    return took


def shooting_picture(camera):
    if nav.page_open(camera):
        nav.close_page(camera)
    handoff.run(camera, 2)
    return handoff.picture(camera)


def display_unchanged(camera, way, before):
    """The shooting screen is as it was, and the same check tells when DISP/BACK is pressed there once."""
    assert way.displays == 0, way.displays
    now = shooting_picture(camera)
    assert stock._same_picture(now, before), f'{stock._differing(now, before)} pixels of the shooting screen differ'
    handoff.tap(camera, 'back')
    handoff.run(camera, 2)
    assert way.displays == 1 and not stock._same_picture(handoff.picture(camera), before), way.displays


@walkthrough('DISP/BACK out of WHITE BALANCE and EDIT/SAVE CUSTOM SETTING leads back to the row in the Focal menu, '
             'five times each, on the X-S10', role='test')
def rounds(camera, guide):
    camera.set_mode_dial('M')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    before, held, took = shooting_picture(camera), [], {}
    for _ in range(5):
        for row, setting in (('WHITE BALANCE', stock.UI_SETP_WB), ('EDIT/SAVE', UI_SETP_CUSTOM_EDIT)):
            to_row(camera, IMAGE_QUALITY, row)
            was = place(camera)
            assert opens(camera, setting, f"stock's screen for {row}") < 1, row
            took.setdefault(row, []).append(back_to_the_row(camera, way, was, row.replace('/', ' ')))
        nav.close_page(camera)                  # under the page stock's own screen holds 360 or 385 blocks, by chance
        held.append(heap.settled(camera))
    times = '; '.join(f'{row}: ' + ', '.join(f'{seconds:.2f}' for seconds in took[row]) for row in took)
    with guide.step(f'DISP/BACK leads back to the row, five times each ({times} s)'):
        pass
    print("in use in stock's heap after each round (bytes, blocks):", held, flush=True)
    grown = [after - first for after, first in zip(held[-1], held[0])]
    assert grown[0] <= KEPT_BYTES and grown[1] <= KEPT_BLOCKS, f"the ways back keep memory of stock's heap: {held}"
    display_unchanged(camera, way, before)
    with guide.step('The display of the shooting screen is as before'):
        pass


@walkthrough("What is set in stock's WHITE BALANCE list is on the Focal row afterwards, and a step inside stock's "
             'screens stays there, on the X-S10', role='test')
def white_balance(camera, guide):
    camera.set_mode_dial('M')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    to_row(camera, IMAGE_QUALITY, 'WHITE BALANCE')
    handoff.run(camera, 1.5)
    was, page = place(camera), handoff.picture(camera)      # the row's value is artwork, so the pictures are compared
    opens(camera, stock.UI_SETP_WB, "stock's WHITE BALANCE list")
    row = stock._wb_row(camera)
    camera._menu_cursor(row + 1, 'the next white balance')
    # LEFT (SET) takes the white balance and leaves the list.
    back_to_the_row(camera, way, was, 'WHITE BALANCE SET', keys=('left',))
    changed = stock._differing(handoff.picture(camera), page)
    with guide.step('LEFT (SET) on the next white balance: back on the row, which shows it'):
        assert 20 < changed < 4000, f"{changed} pixels of the page differ: not the row's value alone"
    opens(camera, stock.UI_SETP_WB, "stock's WHITE BALANCE list")
    assert stock._wb_row(camera) == row + 1, stock._wb_row(camera)
    camera._menu_cursor(row, 'the white balance of before')
    back_to_the_row(camera, way, was, 'WHITE BALANCE SET back', keys=('left',))
    assert stock._differing(handoff.picture(camera), page) < 20, 'the row does not show the white balance of before'
    # CUSTOM 1's measuring screen: DISP/BACK is a step inside stock's screens first.
    opens(camera, stock.UI_SETP_WB, "stock's WHITE BALANCE list")
    stock.open_custom_row(camera, 'CUSTOM 1')
    handoff.tap(camera, 'back')
    handoff.run(camera, 2)
    assert stock._wb_row(camera) == stock.WB_CUSTOM['CUSTOM 1'] and not nav.page_open(camera), camera.state()
    with guide.step("DISP/BACK out of CUSTOM 1's screen shows stock's WHITE BALANCE list"):
        pass
    back_to_the_row(camera, way, was, 'WHITE BALANCE after CUSTOM 1')
    with guide.step('A second DISP/BACK leads back to the row in the Focal menu'):
        # Stock has taken CUSTOM 1 with its MENU/OK: the row shows that, and stock's list opens on it.
        assert 20 < stock._differing(handoff.picture(camera), page) < 4000 and way.displays == 0
    opens(camera, stock.UI_SETP_WB, "stock's WHITE BALANCE list")
    assert stock._wb_row(camera) == stock.WB_CUSTOM['CUSTOM 1'], stock._wb_row(camera)
    back_to_the_row(camera, way, was, 'WHITE BALANCE on CUSTOM 1')


CUSTOM_LIST, CUSTOM_1 = 0x01537d10, 0x015005a8      # stock's EDIT/SAVE CUSTOM SETTING list, and CUSTOM 1's page
MENU_MACHINE = 0x02da316c + 2 * 0x47                # the state of stock's menu machine
A_PAGE, A_QUESTION = 0x08, 0x0a                     # ... with a page of CUSTOM 1's up, and with "OK to save?"


@walkthrough('EDIT/SAVE CUSTOM SETTING left without saving and after a save: DISP/BACK goes one step back in stock\'s '
             'screens and leads to the Focal menu from the first one, on the X-S10', role='test')
def custom_setting(camera, guide):
    """Emulator only: it saves CUSTOM 1."""
    camera.set_mode_dial('M')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    state = lambda: camera.word(MENU_MACHINE) & 0xffff if not MENU_MACHINE & 2 else camera.word(MENU_MACHINE & ~3) >> 16

    def step(key, table, machine, description):
        handoff.tap(camera, key)
        handoff.run(camera, 2)
        assert not nav.page_open(camera) and in_list(camera, table) and state() == machine, (
            description, camera.state(), hex(state()))

    to_row(camera, IMAGE_QUALITY, 'EDIT/SAVE')
    was = place(camera)
    for saves in (False, True):
        opens(camera, UI_SETP_CUSTOM_EDIT, "stock's EDIT/SAVE CUSTOM SETTING list")
        step('menu_ok', CUSTOM_1, A_PAGE, "CUSTOM 1's page")
        step('menu_ok', CUSTOM_1, A_QUESTION, 'the question of SAVE CURRENT SETTINGS')
        step('menu_ok' if saves else 'back', CUSTOM_1, A_PAGE, "CUSTOM 1's page again")
        step('back', CUSTOM_LIST, A_PAGE, "stock's list again")
        took = back_to_the_row(camera, way, was, 'EDIT SAVE, ' + ('saved' if saves else 'not saved'))
        with guide.step(f'CUSTOM 1 {"saved" if saves else "not saved"}: stock\'s page, its list, then the row ({took:.2f} s)'):
            assert way.displays == 0


@walkthrough("DISP/BACK and MENU/OK out of stock's MONOCHROMATIC COLOR grid lead back to the row, with its values, on the "
             'X-S10', role='test')
def monochromatic_color(camera, guide):
    camera.set_mode_dial('M')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    before = shooting_picture(camera)
    to_row(camera, IMAGE_QUALITY, 'FILM SIMULATION')
    menu._film_to(camera, 'down', menu.ACROS)
    took, kept, stored = [], {}, lambda: camera.read(menu.MONO_WC, 1)[0]
    to_row(camera, IMAGE_QUALITY, 'MONOCHROMATIC COLOR')
    was = place(camera)
    for number, (key, out) in enumerate((('up', 'back'), ('up', 'menu_ok'), ('down', 'menu_ok'), (None, 'back'))):
        opens(camera, UI_SETP_MONO_COLOR, "stock's MONOCHROMATIC COLOR grid")
        before_key = stored()
        if key:                                                   # a step in the grid is stored at once
            value = before_key + (1 if key == 'down' else -1)
            camera.press(key, until=lambda: stored() == value, description=f'{key} to store {value}')
        took.append(back_to_the_row(camera, way, was, f'MONOCHROMATIC COLOR {number}', keys=(out,)))
        kept[number] = stored()
        steps = 18 - kept[number]                                 # the row shows what the camera holds now
        reads = f'WC{steps:+3d}' if steps else 'WC  0'
        print(f'{out} after {key}: stored {before_key} -> {kept[number]}, the row reads', nav.focused(camera)[1], flush=True)
        assert nav.focused(camera)[1].startswith(reads), (number, reads, nav.focused(camera))
    times = ', '.join(f'{seconds:.2f}' for seconds in took)
    with guide.step(f'DISP/BACK and MENU/OK lead back to the row, which shows what the camera holds ({times} s)'):
        assert kept[1] == kept[0] - 1 and kept[2] == kept[3] == kept[0], kept      # MENU/OK keeps a step
    to_row(camera, IMAGE_QUALITY, 'FILM SIMULATION')
    menu._film_to(camera, 'up', menu.PROVIA)
    display_unchanged(camera, way, before)


@walkthrough("Quick keys on the way back, a half-press and PLAY out of stock's screen, on the X-S10", role='test')
def keys(camera, guide):
    camera.set_mode_dial('M')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    before = shooting_picture(camera)
    to_row(camera, IMAGE_QUALITY, 'WHITE BALANCE')
    was = place(camera)
    for gap in (0.03, 0.15, 0.3, 0.8):      # at 0.15 s and later the page is open and has no picture yet
        for second in ('back', 'menu_ok', 'down'):
            opens(camera, stock.UI_SETP_WB, "stock's WHITE BALANCE list")
            back_to_the_row(camera, way, was, f'back and {second} after {gap:.2f} s', keys=('back', second), gap=gap)
    with guide.step('DISP/BACK twice, MENU/OK or DOWN right after it: the row in the Focal menu all the same'):
        assert way.displays == 0

    def shoots(what, first_tab=True):
        handoff.until(camera, lambda: camera.mode() == camera.catalog.modes['record'] and not camera.menu_open()
                      and not handoff.active(camera), 6, f'{what}: the shooting screen')
        handoff.run(camera, 1.5)
        assert not nav.page_open(camera) and not handoff.cover_up(camera), (what, camera.state())
        assert focus_area.keys_state(camera) == focus_area.SHOOTING, (what, hex(focus_area.keys_state(camera)))
        nav.open_page(camera)
        assert place(camera)[:4] == FIRST_ROW, (what, place(camera))

    opens_list = lambda: (to_row(camera, IMAGE_QUALITY, 'WHITE BALANCE'),
                          opens(camera, stock.UI_SETP_WB, "stock's WHITE BALANCE list"))
    opens_list()
    camera._half_press(True)
    handoff.run(camera, 0.6)
    camera._half_press(False)
    shoots("a half-press in stock's list")
    for gap in (0.02, 0.12):
        opens_list()
        handoff.tap(camera, 'back')
        handoff.run(camera, gap)
        camera._half_press(True)
        handoff.run(camera, 0.6)
        camera._half_press(False)
        shoots(f'a half-press {gap} s after DISP/BACK')
    with guide.step("A half-press goes to the shooting screen, from stock's list and on the way back"):
        assert way.displays == 0
    opens_list()
    camera.press('playback', until=lambda: camera.mode() == camera.catalog.modes['play'], description='PLAY')
    handoff.run(camera, 1)
    assert not nav.page_open(camera) and not handoff.active(camera), camera.state()
    camera.press('playback', until=lambda: camera.mode() == camera.catalog.modes['record'], description='PLAY again')
    shoots('PLAY')
    with guide.step("PLAY in stock's list goes to playback"):
        pass
    display_unchanged(camera, way, before)


@walkthrough('The focus stick pushed diagonally on the way back from WHITE BALANCE moves no focus frame, on the X-S10',
             role='test')
def stick(camera, guide):
    """Stock is on its shooting screen between its menu and the Focal page, where a push of the stick opens FOCUS AREA and
    moves the frame. Each diagonal is pushed there, right after DISP/BACK, and on the page that is not on the LCD yet."""
    camera.set_mode_dial('M')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    before = shooting_picture(camera)
    to_row(camera, IMAGE_QUALITY, 'WHITE BALANCE')
    was, frame = place(camera), focus_area.stored_frame(camera)
    moments = {'right after DISP/BACK': lambda: True,
               'on the shooting screen': lambda: handoff.active(camera) and not camera.menu_open() and not nav.page_open(camera),
               'on the page before it is seen': lambda: nav.page_open(camera)}
    for name, direction in focus_stick.DIAGONALS.items():
        for moment, is_now in moments.items():
            contact, ids = focus_stick._row(camera, name), camera._ids()

            def push():
                handoff.until(camera, is_now, 3, f'the way back {moment}', way.look)
                camera._drive(contact, True)
                handoff.until(camera, lambda: camera._scanner(contact) == ids.pressed, 1, f'{name} at the key scanner', way.look)
                print('seen by the camera with its menu', 'open' if camera.menu_open() else 'shut', 'and the page',
                      'open' if nav.page_open(camera) else 'shut', flush=True)
                handoff.run(camera, 0.1, way.look)
                camera._drive(contact, False)

            opens(camera, stock.UI_SETP_WB, "stock's WHITE BALANCE list")
            back_to_the_row(camera, way, was, f'the stick {direction} {moment}', then=push)
            print(f'the stick {direction} {moment}: key machine states', sorted(map(hex, way.states)), 'frame',
                  focus_area.stored_frame(camera), flush=True)
            assert focus_area.FOCUS_AREA not in way.states, f'the stick {direction} {moment} opened FOCUS AREA'
            assert focus_area.stored_frame(camera) == frame, (direction, moment, frame, focus_area.stored_frame(camera))
        with guide.step(f'The stick pushed {direction}, three times on the way back: the row, and the frame stays'):
            pass
    # The same push where stock has the stick: the shooting screen, from which it opens FOCUS AREA.
    nav.close_page(camera)
    handoff.run(camera, 1)
    pushed = focus_stick._push(camera, '8DIR_R_U', hold=0.12)
    assert pushed['keys'] == hex(focus_area.FOCUS_AREA) and 0 not in pushed['frame_moved'], pushed
    focus_stick._to_shooting(camera)
    focus_stick._centre(camera)
    display_unchanged(camera, way, before)


def _in_focus_area(camera):
    return focus_area.keys_state(camera) == focus_area.FOCUS_AREA and not nav.page_open(camera)


@walkthrough('MENU/OK in FOCUS AREA leads back to the row in the Focal menu, a half-press to the shooting screen, on '
             'the X-S10', role='test')
def focus_area_back(camera, guide):
    camera.set_mode_dial('M')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    before, took = shooting_picture(camera), []
    for number, keys in enumerate((('menu_ok',), ('menu_ok',), ('menu_ok', 'menu_ok'))):
        to_row(camera, FOCUS, 'FOCUS AREA')
        was = place(camera)
        focus_area.open_focus_area(camera)
        if number == 0:
            for key in ('left', 'back'):     # the frame moves, and goes back to the centre
                handoff.tap(camera, key)
                handoff.run(camera, 1)
                assert _in_focus_area(camera), camera.state()
            assert focus_area.stored_frame(camera) == (0, 0), focus_area.stored_frame(camera)
        took.append(back_to_the_row(camera, way, was, ' and '.join(('FOCUS AREA',) + keys[1:]), keys=keys, gap=0.5))
    times = ', '.join(f'{seconds:.2f}' for seconds in took)
    with guide.step(f'MENU/OK in FOCUS AREA leads back to the row ({times} s)'):
        pass
    focus_area.open_focus_area(camera)
    camera._half_press(True)
    handoff.run(camera, 0.6)
    camera._half_press(False)
    handoff.run(camera, 2)
    assert not nav.page_open(camera) and focus_area.keys_state(camera) == focus_area.SHOOTING, camera.state()
    with guide.step('A half-press in FOCUS AREA goes to the shooting screen'):
        pass
    # The focus stick opens the same screen from the shooting screen: one MENU/OK opens the menu, on its first tab.
    handoff.tap(camera, 'left')
    handoff.run(camera, 1.5)
    assert _in_focus_area(camera), camera.state()
    handoff.tap(camera, 'menu_ok')
    handoff.until(camera, lambda: nav.page_open(camera), 2, 'the Focal menu')
    handoff.run(camera, 1)
    assert focus_area.keys_state(camera) == focus_area.SHOOTING, hex(focus_area.keys_state(camera))
    assert place(camera)[:4] == FIRST_ROW, place(camera)
    nav.close_page(camera)
    handoff.run(camera, 1)
    handoff.tap(camera, 'left')
    handoff.run(camera, 1.5)
    handoff.tap(camera, 'back')              # the frame back to the centre, for the picture below
    handoff.run(camera, 1)
    camera._half_press(True)
    handoff.run(camera, 0.6)
    camera._half_press(False)
    handoff.run(camera, 1.5)
    with guide.step('FOCUS AREA from the focus stick: one MENU/OK opens the Focal menu on its first tab'):
        pass
    display_unchanged(camera, way, before)


@walkthrough("DISP/BACK out of a SET UP row's screen leads back to its page in the Focal menu, on the X-S10", role='test')
def set_up(camera, guide):
    camera.set_mode_dial('A')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    before, took = shooting_picture(camera), []
    for _ in range(3):
        if not nav.page_open(camera):
            stock.to_pc_auto_save(camera)
        was = place(camera)
        opens(camera, stock.UI_SETP_PC_AUTO_SAVE_SETTING, "stock's PC AUTO SAVE SETTING list")
        took.append(back_to_the_row(camera, way, was, 'PC AUTO SAVE', within=SET_UP_WITHIN))
    times = ', '.join(f'{seconds:.2f}' for seconds in took)
    with guide.step(f"DISP/BACK leads back to PC AUTO SAVE's page ({times} s)"):
        pass
    display_unchanged(camera, way, before)


CONNECTION_LIST, USER_LIST = 0x017901c0, 0x0178fc08     # stock's CONNECTION SETTING and USER SETTING lists
SET_UP_TAB = 0x01792c80                                 # the list of the SET UP tab
INFORMATION_ROW = 0x0c                                  # its key in the CONNECTION SETTING list
SET_UP_MACHINE = 2 * 0x48                               # stock's menu machine in SET UP's mode, in ui_machine_states
SET_UP_LIST = 0x03                                      # ... with a list up, and with these over it:
INFORMATION, RESET_QUESTION, REGULATORY, FORMAT_QUESTION = 0x5c, 0x59, 0x5d, 0x0a


def _over_set_up(camera, table, state):
    machine = camera.stock_address('ui_machine_states') + SET_UP_MACHINE
    return in_list(camera, table) and struct.unpack('<H', camera.read(machine, 2))[0] == state


@walkthrough('MENU/OK and DISP/BACK out of INFORMATION, and DISP/BACK out of the next row, REGULATORY and the question of '
             'FORMAT, lead back to the row in the Focal menu, on the X-S10', role='test')
def set_up_pages(camera, guide):
    """These lie over stock's SET UP list with the row and leave it the open table. The way back did not see them: the first key
    ended in stock's list, and every row opened from there led back to that list. Each question is on its CANCEL and gets no
    MENU/OK."""
    camera.set_mode_dial('A')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    before, group = shooting_picture(camera), None
    for name, row, table, state, key in (
            ('CONNECTION SETTING', 'INFORMATION', CONNECTION_LIST, INFORMATION, 'menu_ok'),
            ('CONNECTION SETTING', 'INFORMATION', CONNECTION_LIST, INFORMATION, 'back'),
            ('CONNECTION SETTING', 'RESET WIRELESS SETTING', CONNECTION_LIST, RESET_QUESTION, 'back'),
            ('USER SETTING', 'REGULATORY', USER_LIST, REGULATORY, 'back'),
            ('USER SETTING', 'FORMAT', USER_LIST, FORMAT_QUESTION, 'back')):
        if name == group:
            nav.goto_row(camera, row)           # the way back ended in this list
        else:
            to_row(camera, SET_UP, row, (name,))
        group, was = name, place(camera)
        handoff.press_ok(camera, lambda: _over_set_up(camera, table, state), f"stock's screen for {row}")
        took = back_to_the_row(camera, way, was, f'{row}, {key}', keys=(key,), within=SET_UP_WITHIN)
        with guide.step(f'{row}: {"MENU/OK" if key == "menu_ok" else "DISP/BACK"} leads back to the row ({took:.2f} s)'):
            pass
    display_unchanged(camera, way, before)


BANK, COLOR_ADJUSTMENT = 0x01b60504, 0x01               # the settings bank; the key machine's state in COLOR ADJUSTMENT


@walkthrough('MENU/OK in EVF and LCD COLOR ADJUSTMENT stores the value and leads back to the row in the Focal menu, and '
             'DISP/BACK puts the value back, on the X-S10', role='test')
def color_adjustment(camera, guide):
    """Stock shuts its menu for these two, over the live image in the shooting screen's mode, so MENU/OK there was taken for the
    one that opens the Focal menu: it opened at its first tab, over stock's screen. Q was taken in the same way."""
    camera.set_mode_dial('A')
    way = Way(camera)
    way.picture_of_stocks_list(IMAGE_QUALITY, 'WHITE BALANCE')
    before, group = shooting_picture(camera), 'SCREEN SET-UP'

    def up():
        return (focus_area.keys_state(camera) == COLOR_ADJUSTMENT and not camera.menu_open()
                and not nav.page_open(camera))

    for name, red in (('LCD COLOR ADJUSTMENT', 0x1a4), ('EVF COLOR ADJUSTMENT', 0x1a2)):
        def stored():
            return camera.read(BANK + red, 1)[0]

        first = stored()
        for turn, value, out, after in (('right', first + 1, 'menu_ok', first + 1), ('right', first + 2, 'back', first + 1),
                                      ('left', first, 'menu_ok', first)):
            to_row(camera, SET_UP, name, (group,))
            was = place(camera)
            handoff.press_ok(camera, up, f"stock's {name}")
            camera.press(turn, until=lambda: stored() == value, description=f'{turn} to set red to {value}')
            if out == 'back':
                handoff.tap(camera, 'q')
                handoff.run(camera, 1)
                assert up(), f'{name}: Q left it: {camera.state()}'
            took = back_to_the_row(camera, way, was, f'{name}, {out}', keys=(out,), within=SET_UP_WITHIN)
            assert stored() == after, (name, out, stored(), after)
            with guide.step(f'{name}: {"MENU/OK keeps" if out == "menu_ok" else "DISP/BACK puts back"} the value and leads '
                            f'back to the row ({took:.2f} s)'):
                pass
    display_unchanged(camera, way, before)


@walkthrough("INFORMATION opened in the camera's own menu stays there, on the X-S10", role='test')
def set_up_own_menu(camera, guide):
    camera.set_mode_dial('A')
    to_row(camera, IMAGE_QUALITY, 'WHITE BALANCE')
    handoff.stop_in_stock(camera, lambda: in_list(camera))
    for key in ('left', 'up'):                  # the tab rail, and from its first tab to its last, SET UP
        handoff.tap(camera, key)
        handoff.run(camera, 1)
    handoff.until(camera, lambda: camera.mode() == camera.catalog.modes['setup'] and camera.menu_open(), 6, 'SET UP')
    handoff.tap(camera, 'right')
    handoff.until(camera, lambda: in_list(camera, SET_UP_TAB), 3, "SET UP's list")
    row = next(at for at, line in enumerate(camera.menu_table(SET_UP_TAB)) if line['child'] == CONNECTION_LIST)
    camera._menu_cursor(row, 'CONNECTION SETTING')
    camera.press('menu_ok', until=lambda: _over_set_up(camera, CONNECTION_LIST, SET_UP_LIST),
                 description="stock's CONNECTION SETTING")
    row = next(at for at, line in enumerate(camera.menu_table(CONNECTION_LIST)) if line['key'] == INFORMATION_ROW)
    camera._menu_cursor(row, 'INFORMATION')
    for key in ('menu_ok', 'back'):
        camera.press('menu_ok', until=lambda: _over_set_up(camera, CONNECTION_LIST, INFORMATION),
                     description="stock's INFORMATION")
        handoff.run(camera, 1)
        handoff.tap(camera, key)
        handoff.run(camera, 3)
        assert _over_set_up(camera, CONNECTION_LIST, SET_UP_LIST), camera.state()
        assert not nav.page_open(camera) and not handoff.active(camera), camera.state()
        with guide.step(f"INFORMATION, {'MENU/OK' if key == 'menu_ok' else 'DISP/BACK'}: the camera's own list"):
            pass


def _way_begins(camera):
    """DISP/BACK, and stop as soon as the way back is on."""
    handoff.until(camera, lambda: not handoff.active(camera), 5, 'the hand-over to end')
    handoff.tap(camera, 'back')
    handoff.until(camera, lambda: handoff.active(camera), 3, 'the way back to begin')


@walkthrough("When stock never closes its menu the way back ends by itself, on the X-S10", role='test')
def time_runs_out(camera, guide):
    """A request stock's UI is waiting on (stock_handoff_limit.py) keeps it from taking any key, from the moment its list
    with the row is back. The ring has to go after 15 s in SET UP and after 4 s from the shooting mode's menu
    (XT3_WAY_*_MS)."""
    camera.set_mode_dial('A')
    for name, seconds, setting, to_the_row in (
            ('PC AUTO SAVE in SET UP', 15, stock.UI_SETP_PC_AUTO_SAVE_SETTING, stock.to_pc_auto_save),
            ('WHITE BALANCE', 4, stock.UI_SETP_WB, lambda camera: to_row(camera, IMAGE_QUALITY, 'WHITE BALANCE'))):
        to_the_row(camera)
        opens(camera, setting, f"stock's screen for {name}")
        handoff.until(camera, lambda: not handoff.active(camera), 5, 'the hand-over to end')
        node = camera.catalog.data['observation']['menu_node']
        screen = camera.u32(node)
        handoff.drive(camera, 'back', True)
        handoff.until(camera, lambda: camera.menu_open() and camera.u32(node) != screen, 3, "stock's list with the row")
        keep = limit._hold_token(camera)    # the key is still down: the way back has typed nothing yet
        handoff.run(camera, 0.1, keep)
        handoff.drive(camera, 'back', False)
        handoff.until(camera, lambda: handoff.active(camera), 3, 'the way back to begin', keep)
        start = camera.board.virtual_ticks
        handoff.run(camera, 2, keep)
        assert handoff.active(camera) and handoff.cover_up(camera), (name, camera.state())
        handoff.until(camera, lambda: not handoff.active(camera), seconds + 2, f'{name}: the way back to end', keep)
        took = handoff.seconds(camera, start)
        handoff.run(camera, 1, keep)
        with guide.step(f"{name}: the ring is gone after {took:.1f} s, and stock's list is on the LCD"):
            assert seconds - 1 < took < seconds + 1, took
            assert not handoff.cover_up(camera), 'the loading ring is still on the LCD'
            assert camera.menu_open() and not nav.page_open(camera), camera.state()
        limit._complete_token(camera)
        row, moves = camera.cursor_row(), []
        for key, there in (('down', False), ('up', True)):
            shown = handoff.picture(camera)
            handoff.tap(camera, key)
            moves.append(handoff.until(
                camera, lambda: (camera.cursor_row() == row) == there and handoff.picture(camera) != shown,
                3, f"{name}: {key} in stock's list, on the LCD"))
            handoff.run(camera, 1)
        print(f'{name}: DOWN and UP on the LCD after {moves[0]:.2f} and {moves[1]:.2f} s', flush=True)
        handoff.leave_stock(camera)
        with guide.step(f"{name}: the camera's keys work in stock's list and lead out of it"):
            nav.open_page(camera)
            nav.close_page(camera)


@fitted_lens    # live view needs one
@walkthrough("The USB cable goes in on stock's screen and on the way back from it, on the X-S10", role='test')
def usb_cable(camera, guide):
    """As leave_shooting.py, whose checks these are: stock's USB screen is on the LCD, no key does anything there, and
    after the unplug the camera shoots."""
    def white_balance_list(camera):
        to_row(camera, IMAGE_QUALITY, 'WHITE BALANCE')
        opens(camera, stock.UI_SETP_WB, "stock's WHITE BALANCE list")

    def pc_auto_save(camera):
        stock.to_pc_auto_save(camera)
        opens(camera, stock.UI_SETP_PC_AUTO_SAVE_SETTING, "stock's PC AUTO SAVE SETTING list")

    leave_shooting._cable(camera, guide, (
        ("stock's WHITE BALANCE list", white_balance_list),
        ("stock's WHITE BALANCE list, on the way back", white_balance_list, _way_begins),
        ("stock's PC AUTO SAVE list, on the way back", pc_auto_save, _way_begins)))


@walkthrough("In the camera's own menu DISP/BACK stays in the camera's own menu, on the X-S10", role='test')
def own_menu(camera, guide):
    camera.set_mode_dial('M')
    way = Way(camera)
    to_row(camera, IMAGE_QUALITY, 'WHITE BALANCE')
    handoff.stop_in_stock(camera, lambda: in_list(camera))
    row = next(at for at, line in enumerate(camera.menu_table(IQ_LIST)) if line['key'] == 0x35)
    for _ in range(3):
        while camera.cursor_row() != row:
            now = camera.cursor_row()
            camera.press('up' if now > row else 'down', until=lambda: camera.cursor_row() != now, description='the row')
        camera.press('menu_ok', until=lambda: stock.stock_shows(camera, stock.UI_SETP_WB), description="stock's list")
        handoff.run(camera, 1)
        handoff.tap(camera, 'back')
        handoff.run(camera, 2)
        assert in_list(camera) and not nav.page_open(camera) and not handoff.active(camera), camera.state()
        assert not handoff.cover_up(camera), camera.state()
    with guide.step("WHITE BALANCE in the camera's own menu, three times: DISP/BACK shows the camera's own list"):
        pass
    handoff.tap(camera, 'back')
    handoff.run(camera, 2)
    assert not camera.menu_open() and not nav.page_open(camera) and not way.displays, camera.state()
    with guide.step('Another DISP/BACK closes the menu'):
        nav.open_page(camera)
        assert place(camera)[:4] == FIRST_ROW, place(camera)

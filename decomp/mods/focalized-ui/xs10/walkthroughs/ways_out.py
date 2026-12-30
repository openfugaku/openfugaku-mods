"""X-S10 3.11: every row of the mods opens and every way out of it leads back to shooting.

A freeze passed every guide (owner's camera, 2026-12-26): a page of the mods opened from the camera's own menu, then
DISP/BACK or a half-press. No guide had gone that way. These go through the menu's rows as they are linked in the
camera, so a new row is included without a change here:

- `own_*`: the rows in the camera's own menu, which a photographer reaches with DISP/BACK while
  Fujimod's menu hands a row to stock. `focal_*`: the same rows in Fujimod's menu.
- all rows are opened and left with DISP/BACK, which must show the list they were opened from. One row of each kind
  is also left with a half-press and with the focus stick's LEFT. What sets a kind apart is the code that opens and
  closes it: a list of values or a page, in a list of a tab or below a page, in the shooting tabs or in SET UP (whose
  menu runs in another UI mode), and a row that runs an action.
- `stock_screens*`: stock screens that Fujimod's menu opens, left with DISP/BACK until all is closed. Then the camera's
  own list with that row and a row of the mods there, where the owner's camera froze.

What counts at the end of every way (`shoots`): the LCD shows the scene in front of the lens and follows when another
picture is put there, a half-press focuses on a subject that moved, MENU/OK opens Fujimod's menu and DISP/BACK closes
it. The open flag of stock's menu alone proves nothing: it was 0 in the frozen camera too. At the movie position the
emulated camera finds no peak, with or without a menu before (right after the start: the lens goes from 3920 to 80 and
the result is "not found"), so there the lens must search.

Every page and list is also read off the LCD (`drawn`, `spelled`): text on the lines where stock puts the rows, in the
focused row or value, and all letters of Fujimod's menu. On the owner's card 10 (2026-12-27) the lists of values were
open and empty. Titles and wording are not compared here; own_menu.py does that.

No row is confirmed: a value list is left without MENU/OK in it, and a row that runs an action (BACK UP, CANCEL) is
passed over, except SHOW QR CODE, which only shows a picture. Rows stock's cursor passes over are named in the
report."""
import json
import struct
from collections import Counter
from functools import cache, wraps
from pathlib import Path

from fujimod.walkthroughs import walkthrough

from decomp.mods.focalized_ui.xs10.walkthroughs import _handoff as handoff
from emulator.viewer.xe4_201.walkthrough import fitted_lens
from emulator.viewer.xs10_311 import focal_nav as nav

ROOT = Path(__file__).resolve().parents[5]
OK, BACK, LEFT, RIGHT = 'menu_ok', 'back', 'left', 'right'
IMAGE, SHOOTING, MOVIE, SET_UP = 'IMAGE QUALITY SETTING', 'SHOOTING SETTING', 'MOVIE SETTING', 'SET UP'
CUSTOM_EDIT, INTERVAL, HIGH_SPEED, CONNECTION = 0xce, 0x3db, 0x400, 0x1a8    # the settings of stock's rows
SUBJECTS, NEAR, FOCUSED = ('1000', '2500'), 100, 2    # as af-miss/walkthroughs/bodies/xs10_miss.py
CAPTIONS, CAPTIONS_END, FIRST_LINE, LINE, LINES = 112, 500, 60, 48, 8    # the menu's lines on the LCD, in pixels
FIRST_BAND = 36    # a list of values begins above the first line
STILL = 0.4    # seconds without a change on the LCD
HAND = 0.6    # seconds from what a key did to the next one: stock drops a key while it still draws a page of the mods
PAGE_HAND = 0.2    # the same on Fujimod's page, twice for each key
METERING = 1.5    # seconds the camera gets for the exposure after another scene; a half-press holds it, and focus fails
MANUAL_FOCUS = 0    # stock's FOCUS MODE byte
SET_UP_MODE = 5    # stock's UI mode in SET UP, whose menu shuts for a moment on the way in and out
PLACES_OF_SCENE = (130, 250), (300, 250), (600, 250)    # on the LCD, where no mark of the shooting screen lies
SWEEP = 2000    # half the travel of the lens
PRESSES = 3    # stock's search misses this picture now and then ("!AF" on the LCD, the camera answers)
HAND_OVER = 20_000_000_000    # instructions: past the 12 s of handoff.WALK_SECONDS


@cache
def target():
    return json.loads((ROOT / 'decomp/mods/targets/xs10-311.json').read_text())


def node(camera):
    return camera.u32(camera.catalog.data['observation']['menu_node'])


def rows(camera, table):
    """(key, child) of each row of a list; a page of the mods stands behind its caption table."""
    menus = camera.menu_coverage
    try:
        return [(key, menus._row_child(child)) for key, child in menus._rows(table) or ()]
    except ValueError:    # a list of values of stock's, longer than any list of rows
        return []


def setting(camera, table):
    return struct.unpack('<H', camera.read(table + 4, 2))[0] if table else 0


@cache
def _named(menus):
    return {menus.mod_menu.row_key(address): item for address, item in menus.inventory.items.items()
            if menus.mod_menu.row_key(address) is not None}


def declared(camera, key):
    """The mods' declaration of a row by its key, None for a row of stock's. An entry declared the older way
    (XPP_MENU_ENTRY: ASPECT RATIO, NEGATIVE, LIGHT LEAKS' rows) has no name in the build's list."""
    menus = camera.menu_coverage.mod_menu
    entry = key - menus.layout['entry_item']
    if key not in _named(camera.menu_coverage) and 0 <= entry < menus.word(menus.layout['entries']):
        return dict(name=f'entry {entry}', activate=0, choice_count=1)
    return _named(camera.menu_coverage).get(key)


def name(camera, key):
    item = declared(camera, key)
    return f'row {key:#x}' if item is None else item.get('label_text') or item['name']


def runs_action(item):
    return bool(item['activate']) and not item['choice_count']


def is_page(camera, child):
    menus = camera.menu_coverage.mod_menu
    at = child - menus.page_tables
    return 0 <= at < menus.table_bytes * menus.page_capacity


def mods_rows(camera, table):
    """(index, key, child) of the mods' rows of a list, without the ones that run an action."""
    found = [(at, key, child) for at, (key, child) in enumerate(rows(camera, table)) if declared(camera, key)]
    return [row for row in found if not runs_action(declared(camera, row[1]))]


# The camera's own menu

def answered(camera):
    """Stock's menu drops a key while the camera still answers a request of the last one."""
    handoff.until(camera, lambda: not any(camera.word(handoff.UI_REQUESTS + 4 * at) for at in range(2)), 4,
                  "stock's menu to be done with the last key")


def key(camera, control, done, what, limit=4):
    """One key in the camera's own menu; runs until `done()`."""
    handoff.run(camera, HAND)
    answered(camera)
    camera.__dict__['_ways_before'] = handoff.picture(camera)
    camera.press(control, until=False, description=what)
    handoff.until(camera, done, limit, what)


def to_row(camera, table, index):
    """The cursor of the open list onto row `index`. False when stock's cursor passes over it (a dimmed row, a heading):
    in a short list it goes round and comes back to a row it was on."""
    been = set()
    for _ in range(len(rows(camera, table)) + 2):
        now = camera.cursor_row()
        if now == index:
            return True
        if now in been:
            return False
        been.add(now)
        control = 'down' if now < index else 'up'
        key(camera, control, lambda: camera.cursor_row() != now, f'row {index} of {table:#x}, from row {now}')
        then = camera.cursor_row()
        if min(now, then) < index < max(now, then) and abs(then - now) < len(rows(camera, table)) // 2:
            return False
    raise AssertionError(f'the cursor of {table:#x} is on row {camera.cursor_row()}, not {index}')


def in_list(camera, table, where):
    assert camera.menu_open() and node(camera) == table, (
        f'{where}: the menu shows {node(camera):#x} (open: {camera.menu_open()}), not the list {table:#x}')


def open_row(camera, table, index, control, what):
    """Opens a row; the table it shows."""
    if not to_row(camera, table, index):
        return None
    key(camera, control, lambda: node(camera) != table, f'{what} to open')
    return node(camera)


def visit(camera, table, where, opened, stock_lists=False, below=True, lists=True):
    """Every row of the mods in the open list and below: opened, and left with DISP/BACK. `stock_lists` also goes
    into stock's own lists that hold rows of the mods; without `below` the rows of a page are left out, without
    `lists` the lists of values of this list. MENU/OK and the focus stick's RIGHT take turns."""
    for at, (row, child) in enumerate(rows(camera, table)):
        item = declared(camera, row)
        inside = [] if child is None else mods_rows(camera, child) if item is None or is_page(camera, child) else []
        if item is None and not (stock_lists and child and inside):
            continue
        if item is not None and (runs_action(item) or not lists and not is_page(camera, child)):
            continue
        what = f'{where} > {name(camera, row)}'
        shown = open_row(camera, table, at, RIGHT if len(opened) % 2 else OK, what)
        opened.append(what if shown else f'{what}: dimmed')
        print('WAYS', opened[-1], hex(shown or 0), flush=True)
        if shown is None:
            continue
        drawn(camera, what, len(rows(camera, shown)) if is_page(camera, shown) else None)
        if inside and below:
            assert shown == child, f'{what}: opened {shown:#x}, not its page {child:#x}'
            visit(camera, shown, what, opened)
        key(camera, BACK, lambda: node(camera) != shown or not camera.menu_open(), f'DISP/BACK out of {what}')
        in_list(camera, table, f'DISP/BACK out of {what}')


def out(camera):
    """DISP/BACK until the camera's own menu is closed."""
    for _ in range(6):
        if not camera.menu_open():
            break
        key(camera, BACK, lambda now=(node(camera), camera.menu_open()): (node(camera), camera.menu_open()) != now,
            'DISP/BACK')
    assert not camera.menu_open(), camera.state()


def half_press(camera, seconds=1.0):
    camera._half_press(True)
    handoff.run(camera, seconds)
    camera._half_press(False)
    handoff.run(camera, 0.5)


def without_rest(guide):
    """A guide whose keys do not wait for a quiet screen: each step here waits for what it needs. At shooting, where the
    picture always moves, the harness's wait after a key is most of a minute, and AUTO POWER OFF comes before its end.
    On Fujimod's page a key gets a moment, so that the next one is not taken for the same key held down."""
    @wraps(guide)
    def run(camera, report):
        rest = camera._settle
        camera._settle = lambda quiet: handoff.run(camera, PAGE_HAND) if nav.page_open(camera) else None
        try:
            return guide(camera, report)
        finally:
            camera._settle = rest
    return run


def keep_picture(camera, name='stuck'):
    """The LCD as a file beside the guide's report (a failed step keeps none)."""
    from PIL import Image
    frame, path = camera._frame, Path(camera.output) / f'{name}.png'
    Image.frombytes('RGBA', (frame['width'], frame['height']), bytes(frame['rgba'])).convert('RGB').save(path)
    return path


def grey_of(camera, left, top, right, bottom):
    """The brightest of red, green and blue of each pixel, one list for each column."""
    shown = camera.pixels((left, top, right, bottom))
    return [[max(pixel) for pixel in shown[x::right - left]] for x in range(right - left)]


def letters(columns):
    """How many letters stand in a line of a menu: groups of columns that hold anything but the band's own colour."""
    band = Counter(value for column in columns for value in column).most_common(1)[0][0]
    marked = [any(abs(value - band) > 40 for value in column) for column in columns]
    return sum(now and not before for before, now in zip([False] + marked, marked))


def lines(camera):
    """The number of letters in the caption column of each of the menu's lines."""
    return [letters(grey_of(camera, CAPTIONS, FIRST_LINE + LINE * at + 8, CAPTIONS_END, FIRST_LINE + LINE * (at + 1) - 8))
            for at in range(LINES)]


def focused_line(camera):
    """The letters in the light band of the focused row or value."""
    edge = grey_of(camera, 715, FIRST_BAND, 716, 460)[0]
    at = [y for y, value in enumerate(edge, FIRST_BAND) if value > 140]
    if len(at) < 20:
        return 0
    above_text = [column[0] > 140 for column in grey_of(camera, 0, at[0] + 3, 690, at[0] + 4)]
    left = max((x for x, light in enumerate(above_text) if not light), default=0) + 1
    return letters(grey_of(camera, left, at[0] + 6, 690, at[-1] - 5))


def on_time(camera, wrong, limit=5):
    """Runs until a picture stands still for STILL seconds and `wrong()` finds nothing in it; what it found in the last
    one after `limit` seconds. A picture is read once."""
    last, since, found = None, camera.board.virtual_ticks, 'no picture stood still'

    def right():
        nonlocal last, since, found
        now = handoff.picture(camera)
        if now != last:
            last, since, found = now, camera.board.virtual_ticks, 'no picture stood still'
        elif found == 'no picture stood still' and handoff.seconds(camera, since) >= STILL:
            found = wrong()
        return not found
    try:
        handoff.until(camera, right, limit, 'the picture')
    except TimeoutError:
        return found
    return None


def drawn(camera, what, page=None):
    """The LCD shows the page or list just opened (stock first dims the old list): a page of the mods has its `page` rows on
    the lines stock gives them, in the middle of the eight, and the focused row or value has a text. The open table alone
    does not say so: on the owner's card 10 every value list of these pages was empty (2026-12-27)."""
    def wrong():
        if handoff.picture(camera) == camera.__dict__['_ways_before']:
            return 'the LCD still shows the list above'
        if page is not None:
            filled = [at for at, number in enumerate(lines(camera)) if number > 1]
            first = max(LINES - page, 0) // 2
            if filled != list(range(first, first + min(page, LINES))):
                return f'{page} rows, but text on the lines {[at + 1 for at in filled]}'
        return None if focused_line(camera) else 'the focused line has no text'
    found = on_time(camera, wrong)
    count = camera.__dict__['_ways_drawn'] = camera.__dict__.get('_ways_drawn', 0) + 1
    picture = keep_picture(camera, f'drawn-{count:03}')
    assert not found, f'{what}: {found}; the LCD: {picture}'


def spelled(camera):
    """Fujimod's page has its letters: MENU/OK before the first picture once opened it almost without (2026-12-27)."""
    def wrong():
        for (caption, _), seen in zip(nav.window(camera), lines(camera)):
            wanted = len(caption.replace(' ', ''))
            if seen < 0.7 * wanted:
                return f'{seen} of the {wanted} letters of {caption}'
        return None
    found = on_time(camera, wrong)
    assert not found, f"Fujimod's menu: {found}"


# The end check

def shooting_screen(pixel):
    """Whether the LCD shows the scene of the emulated sensor, colour bars: yellow, green and blue where no mark of the
    shooting screen lies. The white marker that moves over the bars may cover one of the three. `pixel(x, y)` gives red,
    green, blue."""
    seen = [tuple(value > 160 for value in pixel(*place)) for place in PLACES_OF_SCENE]
    odd = [colour for colour, wanted in zip(seen, ((1, 1, 0), (0, 1, 0), (0, 0, 1))) if colour != wanted]
    return not odd or odd == [(1, 1, 1)]


def lcd(camera, x, y):
    frame, at = camera._frame, (y * camera._frame['width'] + x) * 4
    return bytes(frame['rgba'][at:at + 3])


def on_lcd(camera):
    return shooting_screen(lambda x, y: lcd(camera, x, y))


@cache
def grey():
    """Another picture for the lens."""
    from io import BytesIO

    from PIL import Image
    file = BytesIO()
    Image.new('RGB', (960, 640), (128, 128, 128)).save(file, 'BMP')
    return file.getvalue()


def live_view(camera, limit=3):
    """The LCD shows what is in front of the lens: the scene, then another picture put there, then the scene again. The
    seconds until it followed. The count of LCD frames cannot tell: it only rises when the image differs from the last."""
    native, scene = camera.board.native, camera._stock_lens_scene['picture']
    handoff.until(camera, lambda: on_lcd(camera), limit, 'the scene on the LCD')
    native.set_scene_picture(bmp=grey())
    try:
        took = handoff.until(camera, lambda: all(abs(value - 128) < 24 for place in PLACES_OF_SCENE
                                                 for value in lcd(camera, *place)), limit, 'another scene on the LCD')
    finally:
        native.set_scene_picture(scene)
    handoff.until(camera, lambda: on_lcd(camera), limit, 'the first scene on the LCD again')
    return took


def shoots(camera, where):
    """The camera is back at shooting and answers."""
    try:
        handoff.until(camera, lambda: not camera.menu_open() and not nav.page_open(camera), 3, 'the menu to close')
        took = live_view(camera)
        turn = camera.__dict__['_ways_turn'] = 1 - camera.__dict__.get('_ways_turn', 1)
        subject = int(SUBJECTS[turn])
        camera._move_subject(SUBJECTS[turn])
        lens = int(target()['symbols']['lens_focus_position'], 0)
        result = camera.catalog.data['observation']['focus_result']['address']
        manual = camera.read(int(target()['symbols']['input_focus_mode'], 0), 1)[0] == MANUAL_FOCUS
        movie, been, pressed = camera.control_position('mode_dial') == 'F', [], camera.board.virtual_ticks

        def focused():
            been.append(int.from_bytes(camera.read(lens, 2), 'little', signed=True))
            if manual:      # Q may have set it: the lens stays where it is
                assert max(been) - min(been) <= NEAR, been
                return handoff.seconds(camera, pressed) >= 1
            if movie:
                return max(been) - min(been) >= SWEEP
            return abs(been[-1] - subject) <= NEAR and camera.read(result, 1)[0] == FOCUSED
        for press in range(PRESSES):
            handoff.run(camera, METERING)
            camera._half_press(True)
            try:
                handoff.until(camera, focused, 2.5, 'the half-press to focus')
                break
            except TimeoutError:
                if press == PRESSES - 1:
                    raise
            finally:
                camera._half_press(False)
        handoff.run(camera, 0.3)
        nav.open_page(camera)
        spelled(camera)
        camera.press(BACK, until=lambda: not nav.page_open(camera), description="Fujimod's menu to close")
        assert not camera.menu_open() and camera.focal_health().error == 0, camera.focal_health()
        print('WAYS shoots', where, f'the LCD follows the scene after {took:.2f} s, lens at',
              f'{been[-1]}, {press + 1} half-presses', 'MANUAL FOCUS' if manual else '', flush=True)
    except (TimeoutError, AssertionError) as error:
        raise AssertionError(f'{where}: the camera does not shoot again: {error}; the LCD: {keep_picture(camera)}') from error


# From Fujimod's menu into the camera's own

def page_on_lcd(camera):
    """Whether the newest picture of Fujimod's page is the one the LCD shows."""
    drawn, shown = (camera.word(camera.mod_address(f'xpp_osd_publish_{name}_record')) for name in ('published', 'acknowledged'))
    return drawn != 0 and drawn == shown


def focal_place(camera, title, wanted):
    """Opens Fujimod's menu on the stock row whose setting is `wanted`, in the tab `title` or a list below it. Returns
    stock's list of the tab and the row numbers that lead there. Out of stock's FOCUS AREA screen MENU/OK is the way back
    to the page, which takes no key that moves until its first picture is on the LCD (1.0 s after the key)."""
    nav.open_page(camera)
    handoff.until(camera, lambda: page_on_lcd(camera), 5, "the first picture of Fujimod's page on the LCD")
    tab = nav.tab_index(camera, title)
    menus = camera.menu_coverage
    keys = menus._local('xt3_menu_model.c', 'xt3_shown_keys')
    top = menus._key_table(keys[tab])

    def search(table, path, depth):
        for at, (_, child) in enumerate(rows(camera, table)):
            if child and setting(camera, child) == wanted:
                return path + (at,)
        for at, (row, child) in enumerate(rows(camera, table)):
            if child and depth and not declared(camera, row):
                found = search(child, path + (at,), depth - 1)
                if found:
                    return found
        return None

    path = search(top, (), 1)
    assert path, f'no row of setting {wanted:#x} in {title}'
    nav.rail_to(camera, tab)
    for at in path[:-1]:
        nav.goto_index(camera, at)
        depth = nav.state(camera).depth
        camera.press(OK, until=lambda: nav.state(camera).depth == depth + 1, description=f'row {at} of {title}')
    nav.goto_index(camera, path[-1])
    return top, path


def own_menu(camera, title, wanted):
    """The camera's own list with the row: DISP/BACK while Fujimod's menu hands the row to stock stops the hand-over there.
    (Out of the row's screen DISP/BACK leads back to Fujimod's menu.) In SET UP, whose menu runs in another UI mode, stock
    takes that DISP/BACK too and goes one list up; MENU/OK opens the row's list again then."""
    top, path = focal_place(camera, title, wanted)
    lists = [top]
    for at in path[:-1]:
        lists.append(rows(camera, lists[-1])[at][1])
    been = set()

    def list_open():
        if camera.menu_open():
            been.add(node(camera))
        return camera.menu_open() and lists[-1] in been and node(camera) in lists
    handoff.stop_in_stock(camera, list_open)
    for at, below in list(zip(path, lists[1:]))[lists.index(node(camera)):]:
        assert to_row(camera, node(camera), at), f'row {at} of {title} is dimmed'
        key(camera, OK, lambda: node(camera) == below, f'row {at} of {title}')
    return lists[-1]


def report(guide, opened):
    guide.report['ways_out'] = list(opened)
    dimmed = [what for what in opened if what.endswith('dimmed')]
    assert opened and len(dimmed) < len(opened) / 4, (len(opened), dimmed)


def _own_rows(camera, guide, title, wanted, up=0, **more):
    camera.set_mode_dial('F' if more.pop('movie', False) else 'M')
    opened = []
    with guide.step(f"DISP/BACK during a hand-over stops in the camera's own {title}"):
        table = own_menu(camera, title, wanted)
        for _ in range(up):
            key(camera, BACK, lambda now=table: node(camera) != now, 'one list up')
            table = node(camera)
    with guide.step('Every row of the mods opens, and DISP/BACK shows its list again'):
        visit(camera, table, title, opened, **more)
    with guide.step('DISP/BACK closes the menu, and the camera shoots'):
        out(camera)
        shoots(camera, f'after DISP/BACK out of {title}')
    report(guide, opened)


@fitted_lens
@walkthrough("Every row of the mods in the camera's own I.Q. list opens and DISP/BACK leaves it, on the X-S10", role='test')
@without_rest
def own_image(camera, guide):
    _own_rows(camera, guide, IMAGE, CUSTOM_EDIT, below=False)


@fitted_lens
@walkthrough("Every row below the mods' pages in the camera's own I.Q. list opens and DISP/BACK leaves it, on the X-S10",
             role='test')
@without_rest
def own_image_pages(camera, guide):
    _own_rows(camera, guide, IMAGE, CUSTOM_EDIT, lists=False)


@fitted_lens
@walkthrough("Every row of the mods in the camera's own shooting and movie lists opens and DISP/BACK leaves it, on the "
             'X-S10', role='test')
@without_rest
def own_shooting(camera, guide):
    _own_rows(camera, guide, SHOOTING, INTERVAL)
    _own_rows(camera, guide, MOVIE, HIGH_SPEED)


@fitted_lens
@walkthrough("Every row of the mods in the camera's own movie menu opens and DISP/BACK leaves it at the movie position, "
             'on the X-S10', role='test')
@without_rest
def own_movie(camera, guide):
    _own_rows(camera, guide, MOVIE, HIGH_SPEED, movie=True)


@fitted_lens
@walkthrough("Every row of the mods in the camera's own SET UP opens and DISP/BACK leaves it, on the X-S10", role='test')
@without_rest
def own_set_up(camera, guide):
    _own_rows(camera, guide, SET_UP, CONNECTION, up=1, stock_lists=True)


# One row of each kind, left with a half-press and with LEFT

def step_into(camera, path, first):
    """Opens the rows of `path` one below the other: a caption, or a number for that row of the mods in the list.
    `first` is the open list. Returns the list the last row is in and what it shows."""
    table = first
    for at, wanted in enumerate(path):
        listed = [(index, key) for index, (key, _) in enumerate(rows(camera, table)) if declared(camera, key)]
        index, row = listed[wanted] if type(wanted) is int else next(
            place for place in listed if name(camera, place[1]) == wanted)
        what = ' > '.join(map(str, path[:at + 1]))
        control = OK if at % 2 else RIGHT
        assert to_row(camera, table, index), f'{what} is dimmed'
        before = (node(camera), camera.menu_open(), nav.page_open(camera), camera.ui_word())
        key(camera, control, lambda: (node(camera), camera.menu_open(), nav.page_open(camera), camera.ui_word()) != before,
            f'{what} to open')
        above, table = table, node(camera)
        print('WAYS', what, hex(table), 'open', camera.menu_open(), 'page', nav.page_open(camera), flush=True)
        if camera.menu_open():
            drawn(camera, what, len(rows(camera, table)) if is_page(camera, table) else None)
    return above, table


NEGATIVE = 2    # the third row of FILM EFFECTS, after the pages LIGHT LEAKS and FILM BORDERS: a list on the page itself
IMAGE_KINDS = (('FILM EFFECTS',), ('FILM EFFECTS', NEGATIVE), ('FILM EFFECTS', 'LIGHT LEAKS'),
               ('FILM EFFECTS', 'LIGHT LEAKS', 0), ('SMOOTH SKIN EFFECT',))


def left_out(camera, guide, title, wanted, kinds, up=0):
    """LEFT on every kind of row, then DISP/BACK until the menu is closed."""
    with guide.step(f"The focus stick's LEFT leaves each kind of row in the camera's own {title}"):
        first = own_menu(camera, title, wanted)
        for _ in range(up):
            key(camera, BACK, lambda now=first: node(camera) != now, 'one list up')
            first = node(camera)
        for path in kinds:
            above, table = step_into(camera, path, first)
            answered(camera)
            camera.press(LEFT, until=False, description=f'LEFT on {path}')
            handoff.run(camera, 0.6)
            now = node(camera)
            print('WAYS LEFT', path, hex(table), '->', hex(now), 'open', camera.menu_open(), flush=True)
            assert camera.menu_open() and now in (above, table), f'LEFT on {path} went to {now:#x}'
            for _ in range(len(path)):
                if node(camera) != first:
                    key(camera, BACK, lambda now=node(camera): node(camera) != now or not camera.menu_open(), 'DISP/BACK')
            in_list(camera, first, f'DISP/BACK after LEFT on {path}')
    with guide.step('DISP/BACK closes the menu, and the camera shoots'):
        out(camera)
        shoots(camera, f"after LEFT in the camera's own {title}")


def half_out(camera, guide, title, wanted, kinds, up=0):
    for path in kinds:
        with guide.step(f"A half-press on {' > '.join(map(str, path))} in the camera's own {title} goes back to shooting"):
            first = own_menu(camera, title, wanted)
            for _ in range(up):
                key(camera, BACK, lambda now=first: node(camera) != now, 'one list up')
                first = node(camera)
            step_into(camera, path, first)
            half_press(camera)
            shoots(camera, f"a half-press on {path} in the camera's own {title}")


@fitted_lens
@walkthrough("A half-press leaves each kind of row in the camera's own I.Q. list, on the X-S10", role='test')
@without_rest
def half_press_image(camera, guide):
    camera.set_mode_dial('M')
    half_out(camera, guide, IMAGE, CUSTOM_EDIT, IMAGE_KINDS)


@fitted_lens
@walkthrough("A half-press leaves the rows of the mods in the camera's own other lists, and LEFT leaves each kind, on the "
             'X-S10', role='test')
@without_rest
def half_press_others(camera, guide):
    camera.set_mode_dial('M')
    half_out(camera, guide, SHOOTING, INTERVAL, (('INTERVAL PRIORITY MODE',),))
    half_out(camera, guide, SET_UP, CONNECTION, (('USB WEBCAM',),))
    half_out(camera, guide, SET_UP, CONNECTION, (('DEVTOOLS',), ('DEVTOOLS', 0)), up=1)
    left_out(camera, guide, IMAGE, CUSTOM_EDIT, IMAGE_KINDS)
    left_out(camera, guide, SET_UP, CONNECTION, (('DEVTOOLS',), ('DEVTOOLS', 0)), up=1)


@fitted_lens
@walkthrough("TONE CURVE and SHOW QR CODE in the camera's own menu lead back to shooting, on the X-S10", role='test')
@without_rest
def own_actions(camera, guide):
    camera.set_mode_dial('M')
    for path in (('TONE CURVE',), ('SHOW QR CODE',)):
        for leave in (BACK, 'half-press'):
            with guide.step(f'{path[0]}, then {leave}'):
                table = own_menu(camera, IMAGE, CUSTOM_EDIT)
                if path == ('TONE CURVE',):
                    step_into(camera, path, table)
                else:    # its page is Fujimod's menu's only: here the row does nothing (recipe-qr-export/xp4/current.c)
                    index = next(index for index, (row, _) in enumerate(rows(camera, table))
                                 if declared(camera, row) and name(camera, row) == path[0])
                    assert to_row(camera, table, index), f'{path[0]} is dimmed'
                    answered(camera)
                    camera.press(OK, until=False, description=path[0])
                handoff.run(camera, 1)
                if path != ('TONE CURVE',):
                    in_list(camera, table, path[0])
                if leave == BACK:
                    for _ in range(4):
                        if not camera.menu_open() and not nav.page_open(camera):
                            break
                        answered(camera)
                        camera.press(BACK, until=False, description=f'DISP/BACK out of {path[0]}')
                        handoff.run(camera, 0.8)
                        print('WAYS BACK', path, hex(node(camera)), 'open', camera.menu_open(), nav.page_open(camera), flush=True)
                else:
                    half_press(camera)
                shoots(camera, f"{leave} on {path[0]} in the camera's own menu")


# The same rows in Fujimod's menu

def level(camera):
    """What Fujimod's page shows; the picture of SHOW QR CODE lies over the list and has a word of its own."""
    kept, now = camera.__dict__, nav.state(camera)
    if '_ways_code' not in kept:
        kept['_ways_code'] = nav.local_symbol(camera, 'FM_RecipeQr_stage')
    return now.picker, now.depth, now.editor, now.busy, camera.page_kind(), camera.u32(kept['_ways_code'])


def focal_open(camera, index, what):
    """MENU/OK on row `index` of Fujimod's menu. False when nothing opens (a dimmed row)."""
    nav.goto_index(camera, index)
    before = level(camera)
    camera.press(OK, until=False, description=f'{what} to open')
    try:
        handoff.until(camera, lambda: not nav.page_open(camera) or level(camera) != before, 4, f'{what} to open')
    except TimeoutError:
        return False
    return True


def focal_visit(camera, table, where, opened):
    """`visit` in Fujimod's menu."""
    for at, (row, child) in enumerate(rows(camera, table)):
        item = declared(camera, row)
        inside = mods_rows(camera, child) if child and (item is None or is_page(camera, child)) else []
        if item is None and not inside or item is not None and runs_action(item):
            continue
        what = f'{where} > {name(camera, row)}'
        nav.goto_index(camera, at)
        before = level(camera)
        shown = focal_open(camera, at, what)
        opened.append(what if shown else f'{what}: dimmed')
        print('WAYS focal', opened[-1], level(camera) if nav.page_open(camera) else 'closed', flush=True)
        if not shown:
            continue
        assert nav.page_open(camera), f"{what}: Fujimod's menu closed"
        if inside:
            focal_visit(camera, child, what, opened)
        camera.press(BACK, until=lambda: not nav.page_open(camera) or level(camera) == before,
                     description=f'DISP/BACK out of {what}')
        assert nav.page_open(camera) and nav.state(camera).row == at, f'{what}: DISP/BACK left the list'


def focal_top(camera, title):
    """Fujimod's menu on the tab `title`; stock's list behind it."""
    if not nav.page_open(camera):
        nav.open_page(camera)
    tab, menus = nav.tab_index(camera, title), camera.menu_coverage
    nav.rail_to(camera, tab)
    return menus._key_table(menus._local('xt3_menu_model.c', 'xt3_shown_keys')[tab])


def _focal_rows(camera, guide, titles):
    camera.set_mode_dial('M')
    opened = []
    for title in titles:
        with guide.step(f"Every row of the mods in {title} of Fujimod's menu opens, and DISP/BACK shows its list again"):
            focal_visit(camera, focal_top(camera, title), title, opened)
    with guide.step('DISP/BACK closes the menu, and the camera shoots'):
        nav.close_page(camera)
        shoots(camera, "after DISP/BACK out of Fujimod's menu")
    report(guide, opened)


@fitted_lens
@walkthrough("Every row of the mods in I.Q. of Fujimod's menu opens and DISP/BACK leaves it, on the X-S10", role='test')
@without_rest
def focal_image(camera, guide):
    _focal_rows(camera, guide, (IMAGE,))


@fitted_lens
@walkthrough("Every row of the mods in the other tabs of Fujimod's menu opens and DISP/BACK leaves it, on the X-S10",
             role='test')
@without_rest
def focal_others(camera, guide):
    _focal_rows(camera, guide, (SHOOTING, MOVIE, SET_UP))


@fitted_lens
@walkthrough("A half-press and LEFT on each kind of row in Fujimod's menu lead back to shooting, on the X-S10", role='test')
@without_rest
def focal_half_press(camera, guide):
    camera.set_mode_dial('M')
    kinds = [(IMAGE, path) for path in IMAGE_KINDS + (('TONE CURVE',), ('SHOW QR CODE',))]
    kinds += [(SET_UP, ('DEVTOOLS',)), (SET_UP, ('DEVTOOLS', 0))]
    for title, path in kinds:
        with guide.step(f"LEFT, then a half-press on {' > '.join(map(str, path))} in Fujimod's menu"):
            table = focal_top(camera, title)
            for wanted in path:
                listed = [(index, row, child) for index, (row, child) in enumerate(rows(camera, table))
                          if declared(camera, row)]
                index, row, table = listed[wanted] if type(wanted) is int else next(
                    place for place in listed if name(camera, place[1]) == wanted)
                assert focal_open(camera, index, str(path)), f'{path} is dimmed'
            answered(camera)
            camera.press(LEFT, until=False, description=f'LEFT on {path}')
            handoff.run(camera, 0.6)
            print('WAYS focal LEFT', path, level(camera) if nav.page_open(camera) else 'closed', flush=True)
            half_press(camera)
            shoots(camera, f"a half-press on {path} in Fujimod's menu")


# Stock's screens opened from Fujimod's menu, and a row of the mods in the list DISP/BACK shows

def stock_screen(camera, title, wanted):
    """Stock's screen for a row of Fujimod's menu, then DISP/BACK until everything is closed. Returns what was open after
    each DISP/BACK: Fujimod's menu, or for a screen that lies over its list the camera's own."""
    focal_place(camera, title, wanted)
    camera.press(OK, until=lambda: camera.menu_open() and not handoff.active(camera) and not nav.page_open(camera),
                 description=f"stock's screen for setting {wanted:#x}", instruction_limit=HAND_OVER)
    seen = []
    for _ in range(6):
        handoff.run(camera, HAND)
        answered(camera)
        camera.press(BACK, until=False, description=f'DISP/BACK, {wanted:#x}')
        handoff.run(camera, HAND)
        handoff.until(camera, lambda: not handoff.active(camera), 21, "the way back to Fujimod's menu")
        handoff.until(camera, lambda: camera.menu_open() or nav.page_open(camera) or camera.mode() != SET_UP_MODE,
                      6, 'SET UP to close')
        on_time(camera, lambda: None)    # a key counts again once Fujimod's menu is on the LCD
        if not camera.menu_open() and not nav.page_open(camera):
            break
        seen.append("Fujimod's menu" if nav.page_open(camera) else "the camera's own menu")
    print('WAYS stock screen', hex(wanted), seen, flush=True)
    return seen


def _stock_screens(camera, guide, places):
    camera.set_mode_dial('M')
    for title, wanted, up, path in places:
        with guide.step(f"Stock's screen {wanted:#x} of {title}, then DISP/BACK until all is closed"):
            guide.report.setdefault('stock_screens', {})[hex(wanted)] = stock_screen(camera, title, wanted)
            shoots(camera, f"after stock's screen {wanted:#x} of {title}")
        if path:
            with guide.step(f"The camera's own {title}, {' > '.join(map(str, path))}, and DISP/BACK out"):
                first = own_menu(camera, title, wanted)
                for _ in range(up):
                    key(camera, BACK, lambda now=first: node(camera) != now, 'one list up')
                    first = node(camera)
                step_into(camera, path, first)
                out(camera)
                shoots(camera, f"after {path} in the camera's own {title}")


PLACES = {
    'image': ((IMAGE, 0x3c5, 0, ('FILM EFFECTS',)), (IMAGE, CUSTOM_EDIT, 0, ('FILM EFFECTS', 'DATE STAMP')),
              ('AF/MF SETTING', 0x4c5, 0, ()), ('AF/MF SETTING', 0x57b, 0, ()),
              (SHOOTING, INTERVAL, 0, ('INTERVAL PRIORITY MODE',)), (MOVIE, HIGH_SPEED, 0, ('4K BIT RATE',))),
    'set_up': ((SET_UP, 0x118, 1, ('DEVTOOLS',)), (SET_UP, 0x113, 0, ()), (SET_UP, 0x271, 0, ()), (SET_UP, 0x137, 0, ()),
               (SET_UP, CONNECTION, 0, ('USB WEBCAM',)), (SET_UP, 0x1aa, 0, ()), (SET_UP, 0x24b, 0, ()))}


@fitted_lens
@walkthrough("Stock's screens of the shooting tabs lead back to shooting, and so do the camera's own lists, on the X-S10",
             role='test')
@without_rest
def stock_screens(camera, guide):
    _stock_screens(camera, guide, PLACES['image'])


@fitted_lens
@walkthrough("Stock's screens of SET UP lead back to shooting, and so do the camera's own lists, on the X-S10", role='test')
@without_rest
def stock_screens_set_up(camera, guide):
    _stock_screens(camera, guide, PLACES['set_up'])


# The other ways out: PLAY and the mode dial, with a page of the mods, Fujimod's menu or its Q screen open

def state(camera):
    return dict(ui=hex(camera.ui_word()), menu=camera.menu_open(), node=hex(node(camera)), page=nav.page_open(camera),
                kind=camera.page_kind(), dial=camera.control_position('mode_dial'), pictures=camera.frame_sequence())


def told(camera, what):
    print('WAYS', what, json.dumps(state(camera)), flush=True)


def play_and_back(camera, where):
    """PLAY shows playback, PLAY again goes back to shooting."""
    modes = camera.catalog.modes
    answered(camera)
    camera.press('playback', until=False, description=f'PLAY: {where}')
    handoff.until(camera, lambda: camera.mode() == modes['play'], 5, f'playback after PLAY: {where}')
    handoff.run(camera, 1)
    told(camera, f'PLAY {where}')
    camera.press('playback', until=False, description='PLAY to go back to shooting')
    handoff.until(camera, lambda: camera.mode() == modes['record'], 5, f'shooting after PLAY: {where}')


def turn(camera, position, where):
    """The mode dial to `position`; what is open then is closed with DISP/BACK, as a photographer would."""
    camera.set_mode_dial(position)
    handoff.run(camera, 1.5)
    told(camera, f'dial {position} {where}')
    for _ in range(6):
        if not camera.menu_open() and not nav.page_open(camera):
            break
        camera.press(BACK, until=False, description='DISP/BACK')
        handoff.run(camera, 0.6)
    told(camera, f'dial {position} {where}, after DISP/BACK')


@fitted_lens
@walkthrough("PLAY leaves a page of the mods in the camera's own menu, on the X-S10", role='test')
@without_rest
def own_play(camera, guide):
    camera.set_mode_dial('M')
    for path in (('FILM EFFECTS',), ('FILM EFFECTS', 'LIGHT LEAKS')):
        with guide.step(f"PLAY on {path[-1]} in the camera's own menu, PLAY again"):
            step_into(camera, path, own_menu(camera, IMAGE, CUSTOM_EDIT))
            play_and_back(camera, f"{path[-1]} in the camera's own menu")
            shoots(camera, f'after PLAY on {path[-1]}')


@fitted_lens
@walkthrough("The mode dial leaves a page of the mods in the camera's own menu, on the X-S10", role='test')
@without_rest
def own_dial(camera, guide):
    camera.set_mode_dial('M')
    for position in ('A', 'F'):
        with guide.step(f"The mode dial to {position} on FILM EFFECTS in the camera's own menu"):
            step_into(camera, ('FILM EFFECTS',), own_menu(camera, IMAGE, CUSTOM_EDIT))
            turn(camera, position, 'on FILM EFFECTS')
            shoots(camera, f'after the mode dial to {position} on FILM EFFECTS')
    with guide.step('The mode dial back to M'):
        turn(camera, 'M', 'at shooting')
        shoots(camera, 'after the mode dial back to M')


@fitted_lens
@walkthrough("PLAY and the mode dial leave Fujimod's menu and its Q screen, on the X-S10", role='test')
@without_rest
def focal_play_dial(camera, guide):
    camera.set_mode_dial('M')
    openers = (("Fujimod's menu", lambda: nav.open_page(camera)),
               ('the Q screen', lambda: camera.press('quick', until=lambda: camera.page_kind() == 'quick',
                                                     description='the Q screen to open')))
    for where, opens in openers:
        with guide.step(f'PLAY on {where}, PLAY again'):
            opens()
            play_and_back(camera, where)
            shoots(camera, f'after PLAY on {where}')
        for position in ('F', 'M'):
            with guide.step(f'The mode dial to {position} with {where} open'):
                opens()
                turn(camera, position, f'with {where} open')
                shoots(camera, f'after the mode dial to {position} with {where} open')


# AUTO POWER OFF

SHORTEST, POWERING_OFF = 4, 0x0e    # 15 SEC in the list of AUTO POWER OFF (OFF is the last); stock's screen mode


def _power_off(camera, guide, where, opens, screen=True):
    """The camera switches itself off with a menu open as it does at shooting. The emulated camera goes as far as stock's
    screen mode for switching off, with SENSOR CLEANING on the LCD, and stays there; it does so from shooting too.

    `screen=False` is a known gap: Fujimod's menu closes only with the mode, after stock drew SENSOR CLEANING under it, and
    the LCD keeps the menu (2026-12-27). The report says which picture stayed."""
    with guide.step(f'Set AUTO POWER OFF to 15 SEC and open {where}'):
        nav.open_page(camera)
        nav.rail_to(camera, nav.tab_index(camera, SET_UP))
        nav.enter_group(camera, 'POWER MANAGEMENT')
        nav.open_picker(camera, 'AUTO POWER OFF')
        nav.apply_choice(camera, SHORTEST)
        nav.close_page(camera)
        opens()
        on_time(camera, lambda: None)
        menu = handoff.picture(camera)
        assert camera.ui_word() >> 24 == 0, ('the camera is switching off already', state(camera))
    with guide.step(f'No key with {where} open: the camera switches itself off'):
        try:
            took = handoff.until(camera, lambda: camera.mode() == POWERING_OFF, 45, 'the camera to switch off')
            handoff.until(camera, lambda: not camera.menu_open() and not nav.page_open(camera), 3, 'the menu to close')
            try:
                handoff.until(camera, lambda: handoff.picture(camera) != menu, 3, 'the menu to leave the LCD')
            except TimeoutError:
                if screen:
                    raise
            guide.report['menu_left_on_lcd'] = handoff.picture(camera) == menu
        except (TimeoutError, AssertionError) as error:
            raise AssertionError(f'AUTO POWER OFF with {where} open: {error}; the LCD: {keep_picture(camera)}') from error
        print('WAYS power off', where, f'{took:.1f} s, menu left on the LCD:', guide.report['menu_left_on_lcd'], flush=True)


@fitted_lens
@walkthrough("AUTO POWER OFF switches the camera off with a page of the mods open in the camera's own menu, on the X-S10",
             role='test')
@without_rest
def own_power_off(camera, guide):
    camera.set_mode_dial('M')
    _power_off(camera, guide, "FILM EFFECTS in the camera's own menu",
               lambda: step_into(camera, ('FILM EFFECTS',), own_menu(camera, IMAGE, CUSTOM_EDIT)))


@fitted_lens
@walkthrough("AUTO POWER OFF switches the camera off with Fujimod's menu open, on the X-S10", role='test')
@without_rest
def focal_power_off(camera, guide):
    camera.set_mode_dial('M')
    _power_off(camera, guide, "Fujimod's menu", lambda: nav.open_page(camera), screen=False)

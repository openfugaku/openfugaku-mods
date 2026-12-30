"""X-S10 3.11: the mods' pages in the camera's own shooting menu open, show their rows and choices, keep what is chosen,
go back and let the menu close.

A key that stock drops while the Focal menu hands a row over (EDIT/SAVE CUSTOM SETTING here) ends the hand-over in the
camera's own I.Q. list (`_handoff.stop_in_stock`). DISP/BACK out of the row's screen led there too, until it led back to the Focal menu
(way_back.py). That list holds the mods' rows too, and FILM EFFECTS and FUJIMOD open a page of their own. The
pages used to carry the screen number of stock's SAVE DATA SETTING page (0x99, SET UP): DISP/BACK or a half-press on
one of them closed the menu for stock's code while the page stayed on the LCD, and nothing answered any more: no live
view, no photo, no power-off (owner's camera, 2026-12-26; the emulator stops in the same
state). They carry a shooting-menu number now (XPP_REC_PAGE_INDEX, lib/menu/xpp README).

While a list of choices is open, stock looks its page up by that number, and lib/menu gave no answer for the rows of these
pages. Stock found its own page: LENS 1 to LENS 6 of MOUNT ADAPTOR SETTING stood behind the list, and the box of choices
was empty (owner's camera, 2026-12-27, on a page the mods no longer have; the emulator shows the same on LIGHT LEAKS).
Guides that asked only which table is open passed.
The ones here read the LCD: the texts stock asks for while it draws, and which lines of the picture are written on.
Stock asks for all of them again every half second, changed or not, and for the page behind an open list too (emulator).

Reference: stock 3.11 without mods, same keys on its own GRAIN EFFECT row (dial M): the focus stick's RIGHT and MENU/OK
open the same page, one DISP/BACK shows the I.Q. list, the next one closes the menu in mode 3. Stock's own short lists
stand in the middle of the eight lines, not on the first ones: FACE/EYE DETECTION SETTING has its two rows on lines 4 and
5, its four choices on lines 3 to 6, WIND FILTER its two choices on 4 and 5 (emulator)."""
from collections import namedtuple
from contextlib import contextmanager
import re
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.applicability import needs_built

from decomp.mods.focalized_ui.xs10.walkthroughs import _handoff as handoff
from emulator.viewer.xs10_311 import focal_nav as nav

OK, IQ_LIST, IQ = 'menu_ok', 0x0153dc78, 0
REC_PAGE = 0x93    # the screen number of the mods' pages here: a plain list to stock's code (lib/menu/xpp README)
ROWS = ('FILM EFFECTS', 'FUJIMOD')
DRAWING = '\u5647\u4646'     # GVFF: stock asks for its drawings the same way
SECOND = 54_000_000
LINES, LINE_HEIGHT = 8, 48
LENS_IN_USE, FOCAL_LENGTHS = 0x395, 0x100       # stock's MOUNT ADAPTOR SETTING in its settings: a byte, six halfwords

# A row with a list of choices: the mod's variable, the choices in stock's order of drawing, and where SETTINGS.JSN keeps
# the second one. Every row starts on its first choice.
Choices = namedtuple('Choices', 'variable names section field saved')
OFF_ON = 'OFF', 'ON'
PAGES = {
    'FILM EFFECTS': {
        'HALATION': {
            'STRENGTH': Choices('halation_strength', ('OFF', 'WEAK', 'MEDIUM', 'STRONG', 'ULTRA'), 'halation', 'strength', 'weak'),
            'COLOR': Choices('halation_color', ('WARM', 'NEUTRAL', 'RED'), 'halation', 'color', 'neutral'),
            'SIZE': Choices('halation_size', ('REALISTIC', 'MEDIUM', 'LARGE'), 'halation', 'size', 'medium')},
        'LIGHT LEAKS': {
            'LEAKS': Choices('light_leaks_level', ('OFF', 'SUBTLE', 'STRONG'), 'light-leaks', 'leaks', 'subtle'),
            'COLOR': Choices('light_leaks_color', ('WARM', 'RED', 'RAINBOW'), 'light-leaks', 'color', 'red'),
            'EXPIRED': Choices('light_leaks_expired', OFF_ON, 'light-leaks', 'expired', 'on')},
        'FILM BORDERS': {
            'BORDERS': Choices('borders_enabled', OFF_ON, 'film-borders', 'borders', 'on'),
            'STYLE': Choices('borders_style', ('35MM NEGATIVE', '35MM SLIDE', 'INSTANT', 'THIN BLACK', '35-TO-120'),
                             'film-borders', 'style', 'slide')},
        'NEGATIVE': Choices('negative_enabled', OFF_ON, 'film-negative', 'negative', 'on'),
        'DATE STAMP': {
            'STAMP': Choices('date_stamp_on', OFF_ON, 'date-stamp', 'on', 'on'),
            'STYLE': Choices('date_stamp_style', ('ORANGE LED', 'WHITE', 'YELLOW'), 'date-stamp', 'style', 'white'),
            'FORMAT': Choices('date_stamp_format', ("'YY MM DD", "DD MM 'YY", "MM DD 'YY", 'TIME'), 'date-stamp',
                              'format', 'day-month-year'),
            'CORNER': Choices('date_stamp_corner', ('BOTTOM RIGHT', 'BOTTOM LEFT'), 'date-stamp', 'corner', 'left')}},
    'FUJIMOD': {        # no list of choices: BACK UP copies the internal data to the card, and is not pressed here
        'BACK UP INTERNAL DATA': {'BACK UP': None, 'CANCEL': None, 'LAST 64 KB NOT READ, A5 FILL': None}},
}


def wait(camera, seconds):
    end = camera.board.virtual_ticks + int(seconds * SECOND)
    camera.wait_until(lambda: camera.board.virtual_ticks >= end, 'time to pass', seconds=seconds + 5,
                      instruction_limit=int((seconds + 5) * 24 * SECOND))    # up to 24 instructions a tick on four cores


def press(camera, name, label, settle=.8):
    """Press a key and come back `settle` seconds of camera time after it went down, or once the screen is quiet."""
    start = camera.board.virtual_ticks
    camera.press(name, until=False, description=label)
    wait(camera, max(0, settle - (camera.board.virtual_ticks - start) / SECOND))


def node(camera):
    return camera.u32(camera.catalog.data['observation']['menu_node'])


def index(camera, table):
    return struct.unpack('<H', camera.read(table, 2))[0]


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
        if keys[at] == key: return
        press(camera, 'down' if at < keys.index(key) else 'up', 'the cursor to the row', .4)
    raise AssertionError(f'the cursor is on row {camera.cursor_row()}, not on key {key:#x}')


def in_list(camera, where):
    assert camera.menu_open() and node(camera) == IQ_LIST, f'{where}: open {camera.menu_open()}, table {node(camera):#x}'


def shoots_again(camera, menu, where):
    """The menu closed and the camera answers: `menu`, the last picture of the menu, is gone, and MENU/OK opens the
    Focal menu. menu_open alone proves nothing: it is 0 in the frozen camera too, with the mods' page on the LCD. Nor
    does the open table: stock keeps the last one after it closed the menu."""
    assert not camera.menu_open(), f'{where}: the menu is still open'
    assert handoff.picture(camera) != menu, f'{where}: the menu is still on the LCD'
    nav.open_page(camera)
    camera.press('back', until=False, description='close the Focal menu')
    camera.wait_until(lambda: not nav.page_open(camera), 'the Focal menu to close', seconds=5)
    assert camera.focal_health().error == 0, camera.focal_health()


def own_menu(camera):
    """The camera's own I.Q. list: DISP/BACK while EDIT/SAVE CUSTOM SETTING is handed over stops the walk there."""
    nav.open_page(camera)
    nav.rail_to(camera, IQ)
    labels = nav.row_labels(camera)
    nav.goto_index(camera, next(i for i, label in enumerate(labels) if label.startswith('EDIT/SAVE')))
    handoff.stop_in_stock(camera, lambda: camera.menu_open() and node(camera) == IQ_LIST)
    in_list(camera, 'after DISP/BACK during the hand-over')
    return labels


def row_keys(camera, labels):
    rows = camera.menu_table(IQ_LIST)
    assert len(rows) == len(labels), (len(rows), len(labels))
    return {label: rows[labels.index(label)]['key'] for label in ROWS}


class Texts:
    """Every text stock asks for while it draws, with the table that was open: what uilib_text_resolve returned since the
    last clear(). And the pictures these pages had, to notice one that stayed.

    Not the texts asked for between a change of the table and the next new picture on the LCD: stock may draw the page
    before for one round more with the new table open already. 0.05 s after the key it asked for the I.Q. list's texts, at
    0.07 s for FUJIMOD's, and the LCD went from the one to the other (emulator, 2026-12-28). A page that stays on the LCD
    is no less a fault: then no text of the new page counts either, and `drawn` misses them."""

    def __init__(self, camera):
        self.camera, self.board, self.seen, self.pictures = camera, camera.board, set(), {}
        self.entry, self.waiting, self.returns = camera.mod_address('uilib_text_resolve') & ~1, {}, set()
        self.table = self.changed = None        # the open table, and the number of the LCD's picture when it changed

    def of(self, table):
        return {text for opened, text in self.seen if opened == table}

    def points(self, addresses):
        for core in range(4): self.board.native.instruction_points(core, sorted({*self.own, *addresses}))

    def register(self, core, number):
        return self.board.native.reg_read(core, '{"Arm32":{"R":%d}}' % number)

    def __call__(self, cpu, core, pc):
        if pc in self.own: self.previous(cpu, core, pc)
        pc &= ~1
        if self.waiting.get(core) == pc:
            del self.waiting[core]
            address = self.register(core, 0)
            text = self.camera.read(address, 128).decode('utf-16le', 'replace').split('\0')[0] if address else ''
            table, shown = node(self.camera), self.camera.frame_sequence()
            if table != self.table: self.table, self.changed = table, shown
            if text and not text.startswith(DRAWING) and shown != self.changed: self.seen.add((table, text))
        if pc == self.entry:
            self.waiting[core] = back = self.register(core, 14) & ~1
            if back not in self.returns:
                self.returns.add(back)
                self.points({self.entry, *self.returns})

    def clear(self):
        self.seen.clear()

    @contextmanager
    def watched(self):
        self.previous, self.board.instruction_observer = self.board.instruction_observer, self
        self.own = {self.camera.mod_commits.entry} if self.previous is not None else set()   # the runner's: rows chosen
        self.points({self.entry})
        try:
            yield self
        finally:
            self.board.instruction_observer = self.previous
            self.points(())


def in_use(camera, row):
    return row.names[nav.mod_int(camera, row.variable)]


def beside(camera, label, row):
    """What stands beside a row: its choice in use. Three of the pages sum theirs up (the TEXT of their PAGE in the mod)."""
    if isinstance(row, Choices): return in_use(camera, row)
    if label == 'HALATION': return in_use(camera, row['STRENGTH'])
    if label == 'LIGHT LEAKS' and in_use(camera, row['LEAKS']) == 'OFF':
        return 'EXPIRED' if in_use(camera, row['EXPIRED']) == 'ON' else 'OFF'
    if label == 'LIGHT LEAKS': return in_use(camera, row['LEAKS'])
    if label == 'FILM BORDERS': return in_use(camera, row['STYLE']) if in_use(camera, row['BORDERS']) == 'ON' else 'OFF'
    return None


def picture(camera):
    """The LCD right of the tabs, from the title to the last line."""
    frame = camera._frame
    pixels, width = bytes(frame['rgba']), frame['width']
    return b''.join(pixels[4 * (y * width + 110):4 * (y * width + 690)] for y in range(60 + LINES * LINE_HEIGHT))


def lines(camera, top, left, right):
    """({line: how many pixels are written on it}, the lines the cursor's bar is on) of eight lines from `top` down."""
    frame, written, bar = camera._frame, {}, set()
    pixels, width = bytes(frame['rgba']), frame['width']
    for line in range(1, LINES + 1):
        first = top + LINE_HEIGHT * (line - 1)
        shades = b''.join(pixels[4 * (y * width + left) + 1:4 * (y * width + right) + 1:4]
                          for y in range(first + 5, first + LINE_HEIGHT - 5))
        ground = sorted(shades)[len(shades) // 2]
        ink = sum(abs(shade - ground) > 30 for shade in shades)
        if ink > 50: written[line] = ink
        if ground > 120: bar.add(line)
    return written, bar


def middle(count):
    """The lines stock writes `count` rows on."""
    first = 1 + (LINES - count) // 2
    return list(range(first, first + count))


def drawn(camera, texts, where, title, rows, at, choices=None, seconds=.6, tries=12):
    """The LCD shows our page `title` with `rows`, the bar on row `at`; or, over it, our `choices` with the bar on `at`.

    One look is `seconds` long, more than one round of stock's, and the picture must not change in it. The texts of that
    look are exactly the ones that belong there. A text that does not, noted since the last clear() while this table was
    open, is a fault at once: `Texts` leaves the last round of the page before out."""
    table = node(camera)
    want = {title, *rows, *(choices or ())} | {beside(camera, *row) for row in rows.items()} - {None}
    this = at, choices is not None, frozenset(want)

    def texts_wrong():
        seen = texts.of(table)
        return seen != want and f'drawn but not ours: {sorted(seen - want)}; ours but not drawn: {sorted(want - seen)}'

    def wrong():
        if texts_wrong(): return texts_wrong()
        if picture(camera) != before: return 'the picture still changes'
        if texts.pictures.get(before, this) != this: return f'the picture is still the one of {texts.pictures[before]}'
        if choices is None:
            written, bar = lines(camera, 60, 110, 690)
            return (list(written) != middle(len(rows)) or bar != {middle(len(rows))[at]}) and f'written {written}, bar {bar}'
        written, bar = lines(camera, 35, 320, 690)
        behind, _ = lines(camera, 60, 110, 255)
        if list(written) != middle(len(choices)) or bar != {middle(len(choices))[at]}:
            return f'choices written {written}, bar {bar}'
        return list(behind) != middle(len(rows)) and f'rows behind the choices {behind}'

    for _ in range(tries):
        assert texts.of(table) <= want, f'{where}: {texts_wrong()}'
        before = picture(camera)
        texts.clear()
        wait(camera, seconds)
        if not wrong(): break
    assert not wrong(), f'{where}: {wrong()}'
    texts.pictures[before] = this


def to_index(camera, want):
    for _ in range(2 * LINES):
        at = camera.cursor_row()
        if at == want: return
        press(camera, 'down' if at < want else 'up', 'the cursor to the row', .4)
    raise AssertionError(f'the cursor is on row {camera.cursor_row()}, not on row {want}')


def choose(camera, texts, page, title, rows, label):
    """Open a row's list with the focus stick, take its second choice with MENU/OK, and open it again with MENU/OK."""
    row, at, where = rows[label], list(rows).index(label), f'{title} > {label}'
    assert nav.mod_int(camera, row.variable) == 0, (where, nav.mod_int(camera, row.variable))
    for name, now in (('right', 0), (OK, 1)):
        texts.clear()
        press(camera, name, f'open {where}')
        below = node(camera)
        assert below != page, f'{where} with {name}: no list opened'
        drawn(camera, texts, f'{where} with {name}', title, rows, now, row.names)
        if now == 0:
            press(camera, 'down', 'to the second choice')
            drawn(camera, texts, f'{where}, second choice', title, rows, 1, row.names)
        texts.clear()
        press(camera, OK if now == 0 else 'back', f'{"take" if now == 0 else "leave"} {row.names[1]}')
        assert node(camera) == page and nav.mod_int(camera, row.variable) == 1, \
            (where, hex(node(camera)), nav.mod_int(camera, row.variable))
        drawn(camera, texts, f'{where} after {row.names[1]}', title, rows, at)


def visit(camera, texts, title, rows, opened=None):
    """Every row of the open page `title`, or the rows `opened`, and of the pages below it."""
    page = node(camera)
    assert page in pages(camera), f'{title}: table {page:#x} is not ours'
    drawn(camera, texts, title, title, rows, 0)
    drawn(camera, texts, f'{title} in five seconds of nothing', title, rows, 0, seconds=5, tries=1)
    for at, (label, row) in enumerate(rows.items()):
        if row is None or opened and label not in opened: continue
        to_index(camera, at)
        if isinstance(row, Choices):
            choose(camera, texts, page, title, rows, label)
            continue
        texts.clear()
        press(camera, 'right', f'open {label}')
        visit(camera, texts, label, row)
        texts.clear()
        press(camera, 'back', f'back to {title}')
        assert node(camera) == page, f'{label}: DISP/BACK went to {node(camera):#x}'
        drawn(camera, texts, f'{title} after {label}', title, rows, at)


def lens_settings(camera):
    bank = int(camera.target['audit']['persistent']['settings_bank0']['address'], 16)
    return camera.read(bank + LENS_IN_USE, 1), camera.read(bank + FOCAL_LENGTHS, 12)


def lists(rows):
    for row in rows.values():
        if isinstance(row, dict): yield from lists(row)
        elif row: yield row


def every_row(camera, guide, title, opened=None):
    """A page of the mods from its row in the camera's own menu to the saved choices: all its rows, or the ones `opened`."""
    lens = lens_settings(camera)
    chosen = list(lists({label: row for label, row in PAGES[title].items() if not opened or label in opened}))
    with guide.step("Open the camera's own I.Q. list"):
        keys = row_keys(camera, own_menu(camera))
    with Texts(camera).watched() as texts, guide.step(
            f'{title}, {", ".join(opened or ["every row"])}: every choice, and a choice in each list'):
        to_row(camera, keys[title])
        wait(camera, 1.5)
        texts.pictures[picture(camera)] = "the camera's own I.Q. list"
        texts.clear()
        press(camera, 'right', title)
        visit(camera, texts, title, PAGES[title], opened)
        press(camera, 'back', 'back to the list')
        in_list(camera, title)
    with guide.step('The menu closes, the choices are saved, and the settings of MOUNT ADAPTOR SETTING stay'):
        menu = handoff.picture(camera)
        press(camera, 'back', 'close the menu', 2.5)
        shoots_again(camera, menu, f'after {title}')
        want = {(row.section, row.field): row.saved for row in chosen}

        def saved():
            document = saved_settings.saved(camera) or {}
            return {(section, field): document.get(section, {}).get(field) for section, field in want}
        handoff.until(camera, lambda: saved() == want, 20, f'SETTINGS.JSN to keep {want}') if want else None
        assert all(nav.mod_int(camera, row.variable) == 1 for row in chosen)
        assert lens_settings(camera) == lens, (lens_settings(camera), lens)


@needs_built('halation', 'light-leaks', 'film-borders', 'date-stamp')
@walkthrough("FILM EFFECTS in the camera's own menu: HALATION and LIGHT LEAKS show their rows and choices and keep what "
             'is chosen, on the X-S10', role='test')
def light_leaks(camera, guide):
    every_row(camera, guide, 'FILM EFFECTS', ('HALATION', 'LIGHT LEAKS'))


@needs_built('halation', 'light-leaks', 'film-borders', 'date-stamp')
@walkthrough("FILM EFFECTS in the camera's own menu: FILM BORDERS, NEGATIVE and DATE STAMP show their rows and choices and "
             'keep what is chosen, on the X-S10', role='test')
def film_effects(camera, guide):
    every_row(camera, guide, 'FILM EFFECTS', ('FILM BORDERS', 'NEGATIVE', 'DATE STAMP'))


@needs_built('internal-data-backup')
@walkthrough("FUJIMOD in the camera's own menu shows its rows, on the X-S10", role='test')
def fujimod(camera, guide):
    every_row(camera, guide, 'FUJIMOD')


@walkthrough("The mods' pages in the camera's own menu open with the focus stick and MENU/OK, and the menu closes, on "
             'the X-S10', role='test')
def mod_pages(camera, guide):
    with guide.step("DISP/BACK while EDIT/SAVE CUSTOM SETTING is handed over: the camera's own I.Q. list"):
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
                    if row['child'] in known: assert index(camera, row['child']) == REC_PAGE, (label, at)
                press(camera, OK, f'the first row of {label}')
                below = node(camera)
                assert below != page and index(camera, below) == REC_PAGE, f'{label}: its first row opened {below:#x}'
                press(camera, 'back', f'back to {label}')
                assert node(camera) == page, f'{label}: DISP/BACK from its first row went to {node(camera):#x}'
                press(camera, 'back', 'back to the list')
                in_list(camera, label)
            assert opened[0] == opened[1], [hex(page) for page in opened]
    with guide.step('DISP/BACK closes the menu, and the camera shoots again'):
        menu = handoff.picture(camera)
        press(camera, 'back', 'close the menu', 2.5)
        shoots_again(camera, menu, 'after DISP/BACK')


@walkthrough("Half-pressing the shutter button on a mod's page or list in the camera's own menu goes back to shooting, on "
             'the X-S10', role='test')
def half_press(camera, guide):
    for below in ('the page', 'a list of its choices'):
        half_press_on(camera, guide, below)


def half_press_on(camera, guide, below):
    with guide.step(f"Open FILM EFFECTS in the camera's own menu, {below}"):
        keys = row_keys(camera, own_menu(camera))
        to_row(camera, keys['FILM EFFECTS'])
        press(camera, OK, 'FILM EFFECTS')
        page = node(camera)
        assert page in pages(camera), hex(page)
        if below != 'the page':
            press(camera, 'right', 'LIGHT LEAKS')
            page = node(camera)
            assert page in pages(camera), hex(page)
            press(camera, 'right', 'LEAKS')
            assert node(camera) != page and index(camera, node(camera)) == REC_PAGE, hex(node(camera))
    with guide.step(f'Half-press the shutter button on {below}'):
        menu = handoff.picture(camera)
        camera._half_press(True)
        wait(camera, 1.5)
        camera._half_press(False)
        wait(camera, 2.5)
        shoots_again(camera, menu, f'after the half-press on {below}')
        assert nav.mod_int(camera, 'light_leaks_level') == 0

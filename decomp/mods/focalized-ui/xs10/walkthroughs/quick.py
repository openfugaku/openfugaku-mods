"""X-S10 3.11: the Focal Q screen, driven by the Q button, the focus lever and MENU/OK.

The X-S10 board declares no command dial, so the guide steps a tile as a tap does: OK on the focused tile
opens its values (`Focalized_xt3QuickValuesOpen`), the lever moves to the next value and OK applies it. Every
enumerated tile takes another value (the next one stock accepts: a value it refuses is drawn dimmed and leaves
the tile as it was) and then the one it showed; OK on a tile that is not
enumerated opens nothing. BACK and Q close the screen. Each value is read from the screen's published state
(`Focalized_xt3QuickState`, `Focalized_xt3QuickAssignState`), not from stock. The mode dial is turned to M
first: in AUTO stock locks some tiles' values.

The first tile is stock's own: its Q tile builder (0x020ea28c) gives tile 1 the shooting mode popup (UI_MENUCOM
item 0x59, QUICKMENU_SP_TBL, property 0x3c4) whatever the first slot stores, and the first slot of every slot set
stores function 89 (NONE). `FIRST_TILE` is stock's own Q screen on a stock boot (emulator, 2026-12-22, no mods): the
title it showed over tile 1 at each mode dial position. Stock's EDIT/SAVE QUICK MENU (Q held) draws no first tile
and its cursor does not go there, so nothing of stock's writes the first slot.

Holding Q on a tile opens EDIT/SAVE QUICK MENU at it (xt3_quick_edit.c, `Focalized_xt3QuickEditState`): OK opens the
tile's functions, the lever moves to one and OK gives it to the tile. OK on the first tile opens no functions.

The functions a tile can take are the 40 rows of stock's own list (RECMENU_QMENU_SELECT1_TBL 0x015552e0). lib/menu
appends a row for each of its entries after them (ASPECT RATIO first, at index 40), and the Q screen has no tile for
an entry, so those rows are not offered. `q_assign_stock_rows` chooses a stock row for tile 9 and puts it back, with
the bank bytes stock's own applier changed for the same rows (run on a stock RAM image, 2026-12-22: GRAIN EFFECT is
row 3 and stores function 5, SELF-TIMER is row 22 and stores 43, each in the one slot byte of the tile); the
editor lists stock's 40 rows and no more. On a card build that offered index 40, OK there made stock store the 16 tile
set's functions in the 12 tile set: tile 9 SELF-TIMER (43) became HIGHLIGHT TONE (9) and tile 12 LCD BRIGHTNESS (85)
became SHARPNESS (13).

The flash guide applies every mode the FLASH FUNCTION SETTING tile lists (emulator.viewer.xt3_511.focal_quick_flash):
with no flash unit the X-S10 lists M and flash off, the modes its stock row state keeps and its apply takes; MULTI
and COMMANDER are counted out."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.named_checks import Checks

from emulator.viewer.xs10_311 import focal_nav as nav
from emulator.viewer.xt3_511 import focal_quick_flash
from emulator.viewer.xt3_511.focal_nav import clean

PAGE_QUICK_OPEN = 2   # xt3_root.c XT3_PAGE_Q
QUICK_COLUMNS = 4     # xt3_quick_screen.c XT3_Q_COLUMNS
ASSIGN_FIELDS = 'open slot row top count apply_count'.split()
# The mode dial boots at AUTO, where stock locks FOCUS MODE and DYNAMIC RANGE; M is the catalog position the
# X-S10 still setup uses (firmware/x-s10/3.11/walkthrough.json observation.still_setup).
MODE_DIAL = 'M'
# Stock keeps one set of Q slots per tile count and shows the set its Q tile count setting selects
# (UI_SETP_Q_MENU_DISPNUM 0x36d, bank 0 byte 0x25b): by the stored count, the tiles and the bank 0 offset of the
# set's first slot byte. Read from stock's own routines run on a stock RAM image (2026-12-22, no mods): the
# setting's applier stored each count at 0x25b, stock's slot-set routine (0x0114de3c) then named the set, and the
# applier of the first slot property stored a function at these offsets for the set's first, second and last tile.
# A stock X-S10 holds 12 tiles until the setting is changed.
BANK, TILE_COUNT = 0x01b60504, 0x25b
SLOT_SETS = {0: (16, 0x20b), 1: (12, 0x21b), 2: (8, 0x227), 3: (4, 0x22f)}
BANK_BYTES = 0x95f8
NONE = 89             # the function stock keeps in the first slot of every set
# Mode dial position: the title stock's Q screen shows over tile 1 there.
FIRST_TILE = (('M', 'SHOOTING MODE'), ('P', 'SHOOTING MODE'), ('AUTO', 'SHOOTING MODE'), ('SP', 'SCENE POSITION'),
              ('FILTER', 'FILTER'))
LIST_ROWS = 40        # the rows of stock's function list (RECMENU_QMENU_SELECT1_TBL 0x015552e0)
EDIT_FIELDS = 'page slot cursor count applied refused'.split()   # Focalized_xt3QuickEditState, its first six words
EDIT_CLOSED, EDIT_SLOTS, EDIT_CHOICES = 0, 1, 2                   # xt3_look.h XT3_QUICK_EDIT_*
HOLD = 4_000_000_000  # instructions a Q hold may take to open the editor (Focalized_inputQEditHoldMs)
SELF_TIMER_ROW, SELF_TIMER, GRAIN_EFFECT = 22, 43, 5   # list rows and the function ids stock stores for them
GRAIN_EFFECT_ROW = 3  # a row of stock's function list (RECMENU_QMENU_SELECT1_TBL) that the default tiles do not hold


def _open(camera):
    return nav.state(camera).open_page == PAGE_QUICK_OPEN


def _assign(camera):
    """Focalized_xt3QuickAssignState: the values list a tile's OK opened."""
    words = struct.unpack('<6I', camera.read(camera.mod_address('Focalized_xt3QuickAssignState'), 24))
    return dict(zip(ASSIGN_FIELDS, words))


def _text(buffer):
    return bytes(buffer).split(b'\0')[0].decode('utf-8', 'replace')


def _values(camera):
    current = camera.quick_state()
    return [_text(current.values[i]) for i in range(len(current.values))]


def _titles(camera):
    current = camera.quick_state()
    return [_text(current.titles[i]) for i in range(len(current.titles))]


def _tile(camera, slot):
    """What the tile shows: its value text and the choice index it holds (an icon tile shows no text)."""
    return _values(camera)[slot], camera.quick_state().current


def _shown(tile):
    """A tile's value for a step title: its caption without icon glyphs, else its choice number."""
    return clean(tile[0]) or f'value {tile[1] + 1}'


def _move_to(camera, slot):
    """Focus tile `slot`: RIGHT within the row, DOWN within the column (both wrap)."""
    for key, axis in (('right', lambda f: f % QUICK_COLUMNS), ('down', lambda f: f // QUICK_COLUMNS)):
        while axis(camera.quick_state().focus) != axis(slot):
            focus = camera.quick_state().focus
            camera.press(key, until=lambda f=focus: camera.quick_state().focus != f, description=f'Q focus to {slot}')


def _choose(camera, row):
    """OK opens the focused tile's values; the lever moves to `row` (a function of the value count, or an index)
    the short way round, and OK applies it. Returns the value count."""
    camera.press('menu_ok', until=lambda: _assign(camera)['open'] == 1, description='the tile values to open')
    opened = _assign(camera)
    assert opened['count'] >= 1, opened
    count = opened['count']
    row = row(count) if callable(row) else row
    while _assign(camera)['row'] != row:
        before = _assign(camera)['row']
        key = 'down' if (row - before) % count <= count // 2 else 'up'
        camera.press(key, until=lambda before=before: _assign(camera)['row'] != before, description='the value')
    camera.press('menu_ok', until=lambda: _assign(camera)['open'] == 0, description='the value to apply')
    return count


def _edit(camera):
    """Focalized_xt3QuickEditState: EDIT/SAVE QUICK MENU over Q."""
    words = struct.unpack('<6I', camera.read(camera.mod_address('Focalized_xt3QuickEditState'), 24))
    return dict(zip(EDIT_FIELDS, words))


def _hold_q(camera, slot):
    """Q held on Q's focused tile `slot` opens the editor at it."""
    camera.hold_until('quick', lambda: _edit(camera)['page'] == EDIT_SLOTS, description=f'Q held on tile {slot + 1}',
                      instruction_limit=HOLD)
    assert _edit(camera)['slot'] == slot, _edit(camera)


def _edit_back(camera):
    camera.press('back', until=lambda: _edit(camera)['page'] == EDIT_CLOSED, description="BACK to Q's tiles")


def _list_row(camera, row):
    """OK on the editor's slot opens its functions; the lever moves to list row `row` the short way round."""
    camera.press('menu_ok', until=lambda: _edit(camera)['page'] == EDIT_CHOICES, description="the tile's functions")
    count = _edit(camera)['count']
    while _edit(camera)['cursor'] != row:
        before = _edit(camera)['cursor']
        key = 'down' if (row - before) % count <= count // 2 else 'up'
        camera.press(key, until=lambda before=before: _edit(camera)['cursor'] != before, description='the function')


@walkthrough('Show the shooting mode on the first Q tile of the X-S10', role='test')
def q_first_tile(camera, guide):
    checks = Checks(guide)
    start = camera.read(BANK, BANK_BYTES)
    tiles, first = SLOT_SETS[start[TILE_COUNT]]
    checks.check('Stock holds NONE in the first slot of the set in use', start[first] == NONE, stored=start[first])
    for position, title in FIRST_TILE:
        camera.set_mode_dial(position)
        camera.press('quick', until=lambda: _open(camera), description='Q to open')
        current = camera.quick_state()
        shown = clean(_titles(camera)[0])
        with guide.step(f'Mode dial {position}: tile 1 is {title}', shown):
            pass
        checks.check(f'Q: tile 1 is titled {title} with the mode dial on {position}',
                     shown == title and current.focus == 0 and not current.enumerated_mask & 1,
                     shown=shown, focus=current.focus, enumerated_mask=hex(current.enumerated_mask))
        camera.press('menu_ok', until=False)
        checks.check(f'Q: OK on tile 1 opens nothing with the mode dial on {position}',
                     not _assign(camera)['open'] and _open(camera), assign=_assign(camera))
        camera.press('quick', until=lambda: not _open(camera), description='Q to close')
    camera.set_mode_dial(MODE_DIAL)
    camera.press('quick', until=lambda: _open(camera), description='Q to open')
    before = camera.read(BANK, BANK_BYTES)
    _hold_q(camera, 0)
    camera.press('menu_ok', until=False)
    checks.check('EDIT/SAVE QUICK MENU: OK on tile 1 opens no functions', _edit(camera)['page'] == EDIT_SLOTS,
                 edit=_edit(camera))
    _edit_back(camera)
    after = camera.read(BANK, BANK_BYTES)
    changed = _bank_changes(before, after)
    with guide.step('Tile 1 takes no function', clean(_titles(camera)[0])):
        pass
    checks.check('EDIT/SAVE QUICK MENU: tile 1 keeps its slot', not changed and after[first] == NONE,
                 changed=changed, stored=after[first])
    checks.check('Q: tile 1 still shows the shooting mode', clean(_titles(camera)[0]) == 'SHOOTING MODE',
                 title=_titles(camera)[0])
    camera.press('quick', until=lambda: not _open(camera), description='Q to close')
    health = camera.focal_health()
    checks.check('Q: Focal reports no error at the end', not health.error and not health.unfit_on_screen,
                 health=dict(health._asdict()))
    checks.require()


def _bank_changes(before, after):
    return [(hex(offset), before[offset], after[offset]) for offset in range(BANK_BYTES)
            if before[offset] != after[offset]]


@walkthrough('Give a Q tile another stock function on the X-S10', role='test')
def q_assign_stock_rows(camera, guide):
    checks = Checks(guide)
    camera.set_mode_dial(MODE_DIAL)
    start = camera.read(BANK, BANK_BYTES)
    tiles, first = SLOT_SETS[start[TILE_COUNT]]
    tile = 8   # tile 9: the 12 and 16 tile sets hold different functions from here on
    checks.check('Tile 9 holds SELF-TIMER in a set of 12', tiles == 12 and start[first + tile] == SELF_TIMER,
                 tiles=tiles, stored=start[first + tile])
    camera.press('quick', until=lambda: _open(camera), description='Q to open')
    _move_to(camera, tile)
    for row, function, title in ((GRAIN_EFFECT_ROW, GRAIN_EFFECT, 'GRAIN EFFECT'),
                                 (SELF_TIMER_ROW, SELF_TIMER, 'SELF-TIMER')):
        before = camera.read(BANK, BANK_BYTES)
        _hold_q(camera, tile)
        _list_row(camera, row)
        checks.check("EDIT/SAVE QUICK MENU lists stock's functions and no more", _edit(camera)['count'] == LIST_ROWS,
                     count=_edit(camera)['count'])
        with guide.step(f'EDIT/SAVE QUICK MENU for tile 9 on {title}'):
            pass
        camera.press('menu_ok', until=lambda: _edit(camera)['page'] == EDIT_SLOTS, description='OK on the function')
        _edit_back(camera)
        changed = _bank_changes(before, camera.read(BANK, BANK_BYTES))
        shown = clean(_titles(camera)[tile])
        with guide.step(f'Tile 9 is {title}', shown):
            pass
        checks.check(f'Q: {title} chosen for tile 9 stores function {function} in its slot byte only',
                     changed == [(hex(first + tile), before[first + tile], function)] and shown == title,
                     changed=changed, shown=shown)
    with guide.step('Every tile holds its own function', ', '.join(clean(t) for t in _titles(camera) if t)):
        pass
    checks.check('Q: the settings bank ends as it began', camera.read(BANK, BANK_BYTES) == start,
                 changed=_bank_changes(start, camera.read(BANK, BANK_BYTES)))
    camera.press('quick', until=lambda: not _open(camera), description='Q to close')
    health = camera.focal_health()
    checks.check('Q: Focal reports no error at the end', not health.error and not health.unfit_on_screen,
                 health=dict(health._asdict()))
    checks.require()


@walkthrough('Step every Q tile on the X-S10', role='test')
def q_menu(camera, guide):
    checks = Checks(guide)
    camera.set_mode_dial(MODE_DIAL)
    camera.press('quick', until=lambda: _open(camera), description='Q to open')
    current = camera.quick_state()
    mask = current.enumerated_mask
    with guide.step('Open Q'):
        pass
    checks.check('Q: tiles are listed', current.tiles > 0, tiles=current.tiles, enumerated_mask=hex(mask))
    assert camera.page_kind() == 'quick', camera.page_kind()
    titles = _titles(camera)
    stepped, fixed = [], []
    for slot, title in enumerate(titles):
        if not title:
            continue
        _move_to(camera, slot)
        before = _tile(camera, slot)
        if not mask >> slot & 1:
            camera.press('menu_ok', until=False)
            checks.check(f'Q: OK on {title} (not enumerated) opens no values',
                         not _assign(camera)['open'] and _tile(camera, slot) == before and _open(camera),
                         assign=_assign(camera), before=before, after=_tile(camera, slot))
            if _assign(camera)['open']:
                camera.press('back', until=lambda: not _assign(camera)['open'], description='the values to close')
            fixed.append(title)
            continue
        values, tried = None, []
        # The next value first; one stock refuses (drawn dimmed, as stock's popup) leaves the tile as it was,
        # so the values after it are tried in turn.
        for offset in range(1, 64):
            if values is not None and offset >= values:
                break
            try:
                values = _choose(camera, lambda count, offset=offset: (before[1] + offset) % count)
            except (AssertionError, TimeoutError) as error:
                tried.append((offset, repr(error)))
                while _assign(camera)['open']:
                    camera.press('back', until=lambda: not _assign(camera)['open'], description='the values to close')
                break
            tried.append((before[1] + offset) % values)
            if _tile(camera, slot) != before:
                break
        after = _tile(camera, slot)
        with guide.step(f'Q {title}: {_shown(before)} to {_shown(after)}'):
            pass
        checks.check(f'Q: {title} takes another value', after != before and _open(camera), before=before,
                     after=after, values=values, tried=tried)
        stepped.append(title)
        if after == before:
            continue
        _choose(camera, before[1])
        restored = _tile(camera, slot)
        with guide.step(f'Q {title}: back to {_shown(restored)}'):
            pass
        checks.check(f'Q: {title} returns to {_shown(before)}', restored == before, before=before,
                     restored=restored)
    checks.check('Q: every listed tile was tried or opens nothing', len(stepped) + len(fixed) ==
                 len([t for t in titles if t]), stepped=stepped, fixed=fixed)
    checks.check('Q: some tile is enumerated', bool(stepped), stepped=stepped)
    camera.press('back', until=lambda: not _open(camera), description='BACK to close Q')
    with guide.step('BACK closes Q'):
        pass
    camera.press('quick', until=lambda: _open(camera), description='Q to open again')
    camera.press('quick', until=lambda: not _open(camera), description='Q to close Q')
    with guide.step('Q closes Q'):
        pass
    health = camera.focal_health()
    checks.check('Q: Focal reports no error at the end', not health.error and not health.unfit_on_screen,
                 health=dict(health._asdict()))
    checks.require()


@walkthrough('Show the Q tiles of stock\'s tile count on the X-S10', role='test')
def q_tile_count(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    stored = camera.read(BANK + TILE_COUNT, 1)[0]
    assert stored == 1, stored   # 12 tiles: a count other than the 16 the screen has cells for
    tiles, first = SLOT_SETS[stored]
    codes = camera.read(BANK + first, tiles)
    camera.press('quick', until=lambda: _open(camera), description='Q to open')
    titles = _titles(camera)
    with guide.step(f'Q shows the {tiles} tiles of the slot set stock uses',
                    ', '.join(clean(title) for title in titles if title)):
        # A slot whose function has no Q popup shows no tile, so the screen may list fewer.
        assert 0 < camera.quick_state().tiles <= tiles, camera.quick_state().tiles
        assert titles[tiles - 1] and not any(titles[tiles:]), titles
        # One title per function of the set: two tiles are titled alike only when they hold the same function.
        by_function = {}
        for tile, code in enumerate(codes):
            if titles[tile]:
                assert by_function.setdefault(code, titles[tile]) == titles[tile], (tile, code, titles)
        assert len(set(by_function.values())) == len(by_function), by_function
    column = []
    for _ in range(tiles // QUICK_COLUMNS):
        focus = camera.quick_state().focus
        camera.press('down', until=lambda focus=focus: camera.quick_state().focus != focus,
                     description='DOWN the first column')
        column.append(camera.quick_state().focus)
    with guide.step('DOWN wraps within the rows that hold tiles', f'focus {column}'):
        assert column == [*range(QUICK_COLUMNS, tiles, QUICK_COLUMNS), 0], column
    camera.press('quick', until=lambda: not _open(camera), description='Q to close')
    assert camera.focal_health().error == 0


@walkthrough('Choose every flash mode the Q screen offers on the X-S10', role='test')
def q_flash(camera, guide):
    camera.set_mode_dial(MODE_DIAL)
    # M and flash off, both taken (MULTI and COMMANDER are counted out).
    listed = focal_quick_flash.walk(camera, guide)
    assert listed == (2, 0), listed
    assert camera.focal_health().error == 0

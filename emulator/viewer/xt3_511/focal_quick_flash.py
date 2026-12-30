"""Q > FLASH FUNCTION SETTING in an X-Processor 4 Focal Q screen, by native keys.

The flash tile lists the flash modes of the stock Q popup (xt3_quick_model.c popup_keys_tile) through stock's row
state, as the stock menu lists a setting's values: a mode stock counts out is not listed and one it disables is
drawn dimmed, as is one stock's apply refuses (Focalized_xppStockTakes). With no flash unit the stock apply takes some
modes only, so every mode the tile lists undimmed must apply and read back, and a dimmed one must leave the setting
as it was. `walk` opens Q, opens the flash tile's values with OK (`Focalized_xt3QuickValuesOpen`), chooses each listed
mode in turn, then the one it started on, and closes Q. An undimmed mode that does not apply, or a dimmed one that
does, fails the walk."""
import struct

PAGE_QUICK_OPEN = 2   # xt3_root.c XT3_PAGE_QUICK
QUICK_COLUMNS = 4     # xt3_quick_screen.c XT3_Q_COLUMNS
FLASH_TITLE = 'FLASH FUNCTION SETTING'
ASSIGN_FIELDS = 'open slot row top count apply_count dimmed'.split()


def _open(camera):
    return camera.focalized_ui_menu.state(camera.board).open_page == PAGE_QUICK_OPEN


def _assign(camera):
    """Focalized_xt3QuickAssignState: the values list a tile's OK opened."""
    words = struct.unpack('<7I', camera.read(camera.mod_address('Focalized_xt3QuickAssignState'), 28))
    return dict(zip(ASSIGN_FIELDS, words))


def _text(buffer):
    return bytes(buffer).split(b'\0')[0].decode('utf-8', 'replace')


def _move_to(camera, slot):
    """Focus tile `slot`: RIGHT within the row, DOWN within the column (both wrap)."""
    for key, axis in (('right', lambda f: f % QUICK_COLUMNS), ('down', lambda f: f // QUICK_COLUMNS)):
        while axis(camera.quick_state().focus) != axis(slot):
            focus = camera.quick_state().focus
            camera.press(key, until=lambda f=focus: camera.quick_state().focus != f, description=f'Q focus to {slot}')


def _choose(camera, row):
    """OK opens the focused tile's values, DOWN moves to `row` and OK applies it; the value count."""
    camera.press('menu_ok', until=lambda: _assign(camera)['open'] == 1, description='the flash modes to open')
    opened = _assign(camera)
    assert opened['count'] >= 1, opened
    while _assign(camera)['row'] != row:
        before = _assign(camera)['row']
        camera.press('down', until=lambda before=before: _assign(camera)['row'] != before, description='the mode')
    camera.press('menu_ok', until=lambda: _assign(camera)['open'] == 0, description='the mode to apply')
    return opened['count']


def walk(camera, guide, skip=()):
    """Apply every undimmed flash mode the Q tile lists, choose every dimmed one (stock refuses it) and return to the
    first; the number of modes listed and of those dimmed. Rows in `skip` are listed but not chosen: a body whose
    settings-store reference holds no stock write of that mode skips it (the walk would store a value the reference
    never saw); the mode the walk starts on is never skipped."""
    camera.press('quick', until=lambda: _open(camera), description='Q to open')
    titles = [_text(title) for title in camera.quick_state().titles]
    assert FLASH_TITLE in titles, titles
    slot = titles.index(FLASH_TITLE)
    _move_to(camera, slot)
    held = lambda: camera.quick_state().current
    start = held()
    camera.press('menu_ok', until=lambda: _assign(camera)['open'] == 1, description='the flash modes to open')
    count, dimmed = _assign(camera)['count'], _assign(camera)['dimmed']
    with guide.step(f'Q > {FLASH_TITLE}: the modes stock offers'):
        pass
    camera.press('back', until=lambda: _assign(camera)['open'] == 0, description='the flash modes to close')
    assert 0 <= start < count, (start, count)
    assert not dimmed >> start & 1, (start, dimmed)
    assert start not in skip, (start, skip)
    for row in [r for r in range(count) if r != start and r not in skip] + [start]:
        if dimmed >> row & 1:
            applied = _assign(camera)['apply_count']
            _choose(camera, row)
            assert _assign(camera)['apply_count'] == applied and held() == start, (row, _assign(camera), held())
            with guide.step(f'Q > {FLASH_TITLE}: mode {row + 1} of {count} is dimmed and refused'):
                pass
            continue
        _choose(camera, row)
        camera.wait_until(lambda row=row: held() == row, f'the flash tile to hold mode {row + 1}')
        start = row
        with guide.step(f'Q > {FLASH_TITLE}: mode {row + 1} of {count} applied'):
            pass
    for row in skip:
        with guide.step(f'Q > {FLASH_TITLE}: mode {row + 1} of {count} listed, not applied here'):
            pass
    camera.press('quick', until=lambda: not _open(camera), description='Q to close')
    return count, bin(dimmed).count('1')

"""X-T3 5.11: EDIT/SAVE QUICK MENU over Focal's Q (xt3_quick_edit.c). Holding Q on Q's tiles, or from the
shooting display, opens the sixteen slots at the focused tile; a short Q press still closes Q. The d-pad and
the rear dial move through the slots; OK opens the slot's functions, where every function is chosen in turn
and read back from stock's slot setting; BACK on the functions keeps the slot as it was; Q or BACK on the
slots returns to Q's tiles, which show the slot's new function. The slot's original function is restored."""
import struct

from fujimod.walkthroughs import walkthrough

PAGE_QUICK_OPEN = 2                    # xt3_root.c XT3_PAGE_Q
CLOSED, SLOTS, CHOICES = 0, 1, 2       # xt3_look.h XT3_QUICK_EDIT_*
SLOT_COUNT, COLUMNS = 16, 4
FRAME_LIMIT = 6_000_000_000            # instructions a changed page may take to reach the screen
PAGE_QUIET = 250_000_000              # instructions without a new frame: the screen has settled
HOLD = 4_000_000_000                   # instructions a Q hold may take to open the page (Focalized_inputQEditHoldMs)


def _edit(camera):
    """struct Focalized_Xt3QuickEditState."""
    raw = camera.read(camera.mod_address('Focalized_xt3QuickEditState'), 36)
    page, slot, cursor, count, applied, refused, current, held_ms, released_ms = struct.unpack('<6Ii2I', raw)
    return dict(page=page, slot=slot, cursor=cursor, count=count, applied=applied, refused=refused,
                current=current, held_ms=held_ms, released_ms=released_ms)


ROOT_FIELDS = ('registered opens closes active error key_events last_key last_phase steps '
               'gl_state show_tries open_result shown last_error failures').split()


def _root(camera):
    """struct Focalized_Xt3RootProbe (xt3_root.c)."""
    raw = camera.read(camera.mod_address('Focalized_xt3RootProbe'), 4 * len(ROOT_FIELDS))
    return dict(zip(ROOT_FIELDS, struct.unpack(f'<{len(ROOT_FIELDS)}I', raw)))


SLOT_BYTES = 0x181c3a0 + 0x22f  # bank 0's Q slot bytes, properties 0x241..


def _slot_values(camera):
    """The sixteen stored slot values, for a failure's report."""
    return list(camera.read(SLOT_BYTES, SLOT_COUNT))


def _function_keys(camera):
    """The function table's row keys (quick_menu_item_table: rows at +0x14, 8 bytes each), for a failure's
    report."""
    table = camera.stock_address('quick_menu_item_table')
    rows = struct.unpack('<I', camera.read(table + 0x14, 4))[0]
    count = _edit(camera)['count']
    return list(struct.unpack(f'<{2 * count}I', camera.read(rows, 8 * count)))[::2]


def _q_open(camera):
    return camera.focalized_ui_menu.state(camera.board).open_page == PAGE_QUICK_OPEN


def _q_shown(camera):
    """Q is open and its first frame is on the screen."""
    return _q_open(camera) and _root(camera)['shown'] == 1


def _titles(camera):
    state = camera.quick_state()
    return [bytes(state.titles[i]).split(b'\0')[0].decode() for i in range(SLOT_COUNT)]


def _page(camera):
    return _edit(camera)['page']


def _status(camera):
    status = camera.focal_status()
    return dict(laid_out=status.laid_out, requested=status.requested, presented=status.presented)


def _shown(camera, sequence, description):
    """A frame newer than `sequence` reached the screen and the screen settled, with every layout of
    an open page presented: what a step shows is the state it asserts."""
    camera.wait_until(lambda: camera.frame_sequence() != sequence, f'{description}: a new frame',
                      instruction_limit=FRAME_LIMIT)
    camera.settle(PAGE_QUIET)
    if _q_open(camera):
        status = _status(camera)
        assert status['laid_out'] == status['requested'] == status['presented'], (description, status)


def _press(camera, control, until, description):
    """Press `control` until `until()`; a timeout reports how the root's key events, the editor's page and
    its hold times changed while it waited, by instruction count."""
    timeline, last = [], [None]

    def watched():
        root, edit = _root(camera), _edit(camera)
        now = (root['key_events'], root['last_phase'], root['closes'], edit['page'], edit['held_ms'],
               edit['released_ms'])
        if now != last[0]:
            last[0] = now
            timeline.append((camera.board.instructions,) + now)
        return until()
    sequence = camera.frame_sequence()
    try:
        camera.press(control, until=watched, description=description)
        _shown(camera, sequence, description)
    except TimeoutError as error:
        raise AssertionError(f'{description}: {error}; (instructions, key events, last phase, closes, page, '
                             f'held ms, released ms): {timeline}; health {camera.focal_health()}; '
                             f'status {_status(camera)}; root {_root(camera)}') from None


Q_KEY, PRESS_PHASE = 42, 0                # input_bindings_xp4_dials.c XT3_KEY_Q; X70_MENU_KEY_PRESS


def _short_q(camera, until, description):
    """A short Q press: Q is let go as soon as the page has taken the press. The harness's default press
    lasts longer than the 1.5 s hold by the camera's clock in the emulator."""
    before = _root(camera)['key_events']

    def taken():
        root = _root(camera)
        return root['key_events'] != before and root['last_key'] == Q_KEY and root['last_phase'] == PRESS_PHASE
    sequence = camera.frame_sequence()
    camera.hold_until('quick', taken, description=f'{description}: the press taken')
    camera.wait_until(until, description)
    _shown(camera, sequence, description)


def _hold_q(camera, description):
    sequence = camera.frame_sequence()
    camera.hold_until('quick', lambda: _page(camera) == SLOTS, description=description, instruction_limit=HOLD)
    _shown(camera, sequence, description)


def _slot_move(slot, key):
    if key in ('left', 'right'):
        return slot - slot % COLUMNS + (slot % COLUMNS + (1 if key == 'right' else -1)) % COLUMNS
    return (slot + (COLUMNS if key == 'down' else -COLUMNS)) % SLOT_COUNT


def _open_choices(camera):
    _press(camera, 'menu_ok', lambda: _page(camera) == CHOICES, 'the slot\'s functions')
    edit = _edit(camera)
    assert edit['cursor'] == edit['current'], edit


def _cursor_to(camera, index):
    count = _edit(camera)['count']
    while _edit(camera)['cursor'] != index:
        cursor = _edit(camera)['cursor']
        key = 'down' if (index - cursor) % count <= count // 2 else 'up'
        _press(camera, key, lambda cursor=cursor: _edit(camera)['cursor'] != cursor, 'the function cursor')


def _choose(camera, index):
    """Choose function `index` for the open slot with OK; the page returns to the slots."""
    _cursor_to(camera, index)
    applied = _edit(camera)['applied']
    _press(camera, 'menu_ok', lambda: _page(camera) == SLOTS, 'the function to be chosen')
    edit = _edit(camera)
    assert edit['current'] == index and edit['applied'] == applied + 1 and edit['refused'] == 0, (
        index, edit, _slot_values(camera), _function_keys(camera))


@walkthrough('Hold Q to edit the Q menu on the X-T3', role='test', feature='focalized_ui')
def edit_quick_menu(camera, guide):
    # A short Q press opens Q, and another closes it on its release.
    _short_q(camera, lambda: _q_shown(camera), 'Q to open')
    assert _page(camera) == CLOSED
    tiles = _titles(camera)
    _short_q(camera, lambda: not _q_open(camera), 'a short Q press to close Q')
    with guide.step('A short Q press closes Q'):
        assert _page(camera) == CLOSED

    # Holding Q from the shooting display opens Q, then the slots at its focused tile.
    _hold_q(camera, 'Q held from the shooting display')
    with guide.step('Hold Q from the shooting display: EDIT/SAVE QUICK MENU at A1'):
        edit = _edit(camera)
        assert _q_open(camera) and edit['page'] == SLOTS and edit['slot'] == 0, edit
        assert edit['count'] > 1 and 0 <= edit['current'] < edit['count'], edit
    _press(camera, 'back', lambda: _page(camera) == CLOSED, 'BACK to Q\'s tiles')
    with guide.step('BACK returns to Q'):
        assert _q_open(camera) and _titles(camera) == tiles

    # Holding Q on Q's tiles opens the slots at the focused tile; the d-pad and rear dial move through them.
    _press(camera, 'right', lambda: camera.quick_state().focus == 1, 'Q focus to B1')
    _hold_q(camera, 'Q held on Q')
    with guide.step('Hold Q on Q: EDIT/SAVE QUICK MENU at the focused tile'):
        assert _edit(camera)['slot'] == 1 and _q_open(camera), _edit(camera)
    for key in ('right', 'down', 'left', 'up', 'left', 'up', 'down'):
        slot = _edit(camera)['slot']
        want = _slot_move(slot, key)
        _press(camera, key, lambda want=want: _edit(camera)['slot'] == want, f'{key} to slot {want}')
    for steps in (1, 1, -1):
        want = (_edit(camera)['slot'] + steps) % SLOT_COUNT
        camera.turn_dial('rear_command_dial', steps, until=lambda want=want: _edit(camera)['slot'] == want,
                         description=f'the rear dial to slot {want}')
    with guide.step('The d-pad and rear dial move through the slots'):
        assert _edit(camera)['slot'] == 1

    # Every function, chosen in turn for slot B1 and read back from the slot's setting.
    original = _edit(camera)['current']
    count = _edit(camera)['count']
    applied = _edit(camera)['applied']      # counts from boot: a guide before this one may have chosen functions
    assert original < count, ('B1 holds a function with no row', _slot_values(camera), _edit(camera))
    _open_choices(camera)
    with guide.step('OK opens the slot\'s functions'):
        assert _page(camera) == CHOICES
    _press(camera, 'down', lambda: _edit(camera)['cursor'] == (original + 1) % count, 'the next function')
    _press(camera, 'back', lambda: _page(camera) == SLOTS, 'BACK to the slots')
    with guide.step('BACK on the functions keeps the slot\'s function'):
        assert _edit(camera)['current'] == original and _edit(camera)['applied'] == applied
    for step in range(1, count + 1):
        index = (original + step) % count
        _open_choices(camera)
        _choose(camera, index)
        with guide.step(f'Choose function {index + 1} of {count} for B1', hold=0.05):
            pass
    with guide.step('Every function was assigned to B1, ending on its own'):
        assert _edit(camera)['current'] == original and _edit(camera)['applied'] == applied + count

    # Another function on B1 shows on Q's tiles once Q returns; then the original is restored.
    _open_choices(camera)
    _choose(camera, (original + 1) % count)
    _short_q(camera, lambda: _page(camera) == CLOSED, 'Q to return to Q\'s tiles')
    changed = _titles(camera)
    with guide.step('Q returns to Q, whose B1 tile shows its new function'):
        assert _q_open(camera) and changed[1] != tiles[1], (tiles[1], changed[1])
        assert [t for i, t in enumerate(changed) if i != 1] == [t for i, t in enumerate(tiles) if i != 1]
    _hold_q(camera, 'Q held again')
    _open_choices(camera)
    _choose(camera, original)
    _press(camera, 'back', lambda: _page(camera) == CLOSED, 'BACK to Q\'s tiles')
    with guide.step('B1 holds its original function again'):
        assert _titles(camera) == tiles
    _press(camera, 'back', lambda: not _q_open(camera), 'BACK to close Q')
    assert camera.focal_health().error == 0

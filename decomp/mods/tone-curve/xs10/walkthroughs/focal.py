"""X-S10 3.11 with Focalized UI: I.Q. > TONE CURVE on the Focal page opens Focal's own TONE CURVE editor
(focalized-ui/xt3_tone_curve.c) on the target's HIGHLIGHT and SHADOW settings, and on nothing else. With Focalized UI
on the card MENU/OK opens the Focal page, not stock's menu, so these guides take the place of the stock-menu popup's
(DISP/BACK restores, keys restart AUTO POWER OFF); a build without Focalized UI is not offered them.

The X-S10 names them in its target facts: HIGHLIGHT 0x471 and SHADOW 0x473 (XPP_SETP_HIGHLIGHT, XPP_SETP_SHADOW),
whose keys 0..12 are the half steps +4 .. -2 (XPP_TONE_CURVE_HALF_KEYS: key = 8 - value in half units). The X-T3's
numbers for them, 0x31e and 0x320, are UI_SETP_Q_MENU_SELECT2 and Q_MENU_SELECT4 on the X-S10: which settings the
Q menu's slots 2 and 4 hold. The editor takes UP/DOWN as one half step of the selected axis, applied at once,
LEFT/RIGHT as HIGHLIGHT/SHADOW, MENU/OK as SET and DISP/BACK as cancel, which applies the opening values again.

What stock holds is read from stock's own store, not from the editor: bank 0 of the settings
(settings_bank0 0x1b60504, the audit.persistent fact). Stock's store reader 0x011316f0 keeps HIGHLIGHT and SHADOW of
the mode index the camera is in at M (4) at bank 0 +0x304 and +0x306, as the code of column 0 of the setting's conv
row (setp_conv_tables 0x01788e80: row k stores 12 - k and holds the value in tenths, (8 - k) * 5). Each step must
change that byte from the opening key's code to the new key's, and stock's own row for the stored code must name
the value the editor shows; the bytes stock reads for Q MENU SELECT2 and SELECT4 (bank 0 +0x20c and +0x20e, the
reader's cases 0x31e and 0x320) must hold through open, move, cancel and SET. Besides the setting, a commit rewrites
the half-word at bank 0 +0x7a7c (not identified; no Q MENU or tone setting is read there); every other byte of the
bank must hold. Reopening the editor reads the two settings back through setp_effective_get. The mode dial is
turned to M first: in AUTO stock disables the I.Q. tone rows.

The guide of one axis at a time keeps HIGHLIGHT, then SHADOW, with MENU/OK and checks each in stock's store and on
stock's own row value. The editor stands in for the tone-curve mod's popup, whose two choices are these axes: the row
that opened it must be the mod's TONE CURVE row (`Focalized_xt3ToneCurveState.item`).

The AUTO POWER OFF guide is the Focal counterpart of the stock TONE CURVE popup's AUTO POWER OFF check: each key the editor
takes must restart stock's inactivity timer (UI timer 3), or the camera powers off while the editor is in use."""
import struct

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

from emulator.viewer.xs10_311 import focal_nav as nav

IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
ROW = 'TONE CURVE'
MODE_DIAL = 'M'
AXES = ('HIGHLIGHT', 'SHADOW')
LOWEST, HIGHEST = -4, 8          # half units: -2 .. +4
SETTINGS_BANK0, SETTINGS_BANK0_SIZE = 0x1b60504, 0x95f8
Q_MENU_SLOTS = {'Q MENU SELECT2 (0x31e)': 0x20c, 'Q MENU SELECT4 (0x320)': 0x20e}
PROPERTIES = (0x471, 0x473)      # XPP_SETP_HIGHLIGHT, XPP_SETP_SHADOW
STORE = (0x304, 0x306)           # bank 0 bytes of HIGHLIGHT and SHADOW at mode index 4
COMMIT_WORD = {0x7a7c, 0x7a7d}   # rewritten by every commit
SETP_CONV_TABLES = 0x01788e80    # target setp_conv_tables: a row-table pointer per property
CONV_ROW = struct.Struct('<4I')
UI_IDLE_TIMER = 0x01c1b080       # target XPP_MENU_UI_IDLE_TIMER: stock's UI timer 3 handle (0: not running)
# struct Focalized_Xt3ToneCurveState: open, selected, highlight, shadow, saved_highlight, saved_shadow, apply_count.
EDITOR = struct.Struct('<IIiiiiI')
EDITOR_ITEM = 32                 # its last word: the lib/menu item whose row opened the editor, 0 for a stock row
ITEM = 'tone_curve_item'
EDITOR_FIELDS = 'open selected highlight shadow saved_highlight saved_shadow apply_count'.split()


def _key(half):
    return HIGHEST - half


def _text(half):
    return '0' if half == 0 else f'{"+" if half > 0 else "-"}{abs(half) // 2}{".5" if half % 2 else ""}'


def _editor(camera):
    words = EDITOR.unpack(camera.read(camera.mod_address('Focalized_xt3ToneCurveState'), EDITOR.size))
    return dict(zip(EDITOR_FIELDS, words))


def _value(editor, axis):
    return editor['shadow' if axis else 'highlight']


def _bank(camera):
    return bytes(camera.read(SETTINGS_BANK0, SETTINGS_BANK0_SIZE))


def _diff(before, after):
    return {offset: (before[offset], after[offset]) for offset in range(len(before)) if before[offset] != after[offset]}


def _q_slots(bank):
    return {name: bank[offset] for name, offset in Q_MENU_SLOTS.items()}


def _to_tone_curve(camera, guide):
    if camera.control_position('mode_dial') != MODE_DIAL:
        with guide.step('Turn the mode dial to M'):
            camera.set_mode_dial(MODE_DIAL)
    nav.open_page(camera)
    tab = nav.tab_index(camera, IMAGE_QUALITY)
    if nav.state(camera).tab != tab:
        nav.rail_to(camera, tab)
    nav.goto_row(camera, ROW)


def _open_editor(camera, guide):
    with guide.step('MENU/OK opens the TONE CURVE editor'):
        camera.press('menu_ok', until=lambda: _editor(camera)['open'] == 1, description='the TONE CURVE editor')
    return _editor(camera)


def _select(camera, axis):
    if _editor(camera)['selected'] != axis:
        camera.press('right' if axis else 'left', until=lambda: _editor(camera)['selected'] == axis,
                     description=f'{AXES[axis]} to be selected')


def _conv_rows(camera, prop):
    """(stored code, value in tenths) of each key of the setting's stock conv row table, by key."""
    table = struct.unpack('<I', camera.read(SETP_CONV_TABLES + 4 * prop, 4))[0]
    rows = []
    for key in range(16):
        code, _, _, tenths = CONV_ROW.unpack(camera.read(table + CONV_ROW.size * key, CONV_ROW.size))
        if code in (0xffff, 0xffffffff):
            break
        rows.append((code, tenths - (1 << 32) if tenths >= 1 << 31 else tenths))
    return rows


class _Store:
    """Stock's bank 0 as the editor runs."""

    def __init__(self, camera):
        self.camera = camera
        self.opening = _bank(camera)
        self.q_slots = _q_slots(self.opening)
        self.rows = [_conv_rows(camera, prop) for prop in PROPERTIES]
        assert all(len(rows) == HIGHEST - LOWEST + 1 for rows in self.rows), self.rows

    def check_q_slots(self, when):
        now = _q_slots(_bank(self.camera))
        assert now == self.q_slots, f'{when}: the Q MENU slot settings changed {self.q_slots} -> {now}'

    def held(self, axis, bank=None):
        """(key, value in tenths) of the axis as stock stores it."""
        code = (bank or _bank(self.camera))[STORE[axis]]
        keys = [key for key, (stored, _) in enumerate(self.rows[axis]) if stored == code]
        assert len(keys) == 1, (AXES[axis], code, self.rows[axis])
        return keys[0], self.rows[axis][keys[0]][1]

    def check_holds(self, axis, half, bank=None):
        """Stock stores the key of `half` for the axis, and its own row says that is `half` half steps."""
        assert self.held(axis, bank) == (_key(half), half * 5), (AXES[axis], self.held(axis, bank), _key(half), half)

    def check_rest(self, when, allowed=()):
        """Bank 0 differs from the opening bank only in the commit word and the `allowed` axes' bytes."""
        extra = set(_diff(self.opening, _bank(self.camera))) - COMMIT_WORD - {STORE[axis] for axis in allowed}
        assert not extra, f'{when}: other settings changed: {sorted(hex(offset) for offset in extra)}'


def _step(camera, guide, store, axis, up):
    """One UP or DOWN on the selected axis: the editor applies it and stock stores the new key."""
    before_editor, before_bank = _editor(camera), _bank(camera)
    value = _value(before_editor, axis)
    expected = value + (1 if up else -1)
    assert LOWEST <= expected <= HIGHEST, (AXES[axis], value, up)
    with guide.step(f'{AXES[axis]} {_text(expected)}'):
        store.check_holds(axis, value, before_bank)
        camera.press('up' if up else 'down',
                     until=lambda: _value(_editor(camera), axis) == expected and
                     _editor(camera)['apply_count'] == before_editor['apply_count'] + 1,
                     description=f'{AXES[axis]} to reach {_text(expected)}')
        camera.wait_until(lambda: _bank(camera)[STORE[axis]] != before_bank[STORE[axis]],
                          f'stock to store {AXES[axis]}', seconds=5)
        after = _bank(camera)
        store.check_holds(axis, expected, after)
        extra = set(_diff(before_bank, after)) - COMMIT_WORD - {STORE[axis]}
        assert not extra, (AXES[axis], {hex(k): v for k, v in _diff(before_bank, after).items()})
        store.check_q_slots(f'{AXES[axis]} {_text(expected)}')
    return expected


def _moves(value, target):
    return [target > value] * abs(target - value)


@needs_built('focalized-ui')
@walkthrough('DISP/BACK restores and MENU/OK keeps TONE CURVE on the X-S10 Focal page, and only it', role='test')
def back_restores(camera, guide):
    _to_tone_curve(camera, guide)
    store = _Store(camera)
    opened = _open_editor(camera, guide)
    h0, s0 = opened['highlight'], opened['shadow']
    assert (opened['saved_highlight'], opened['saved_shadow']) == (h0, s0), opened
    assert LOWEST <= h0 <= HIGHEST and LOWEST <= s0 <= HIGHEST, opened
    with guide.step('Opening the editor writes nothing, and it shows what stock stores'):
        assert not _diff(store.opening, _bank(camera)), 'the editor wrote stock when it opened'
        store.check_holds(0, h0)
        store.check_holds(1, s0)
        store.check_q_slots('open')

    # Move: one half step on each axis, away from its end.
    _select(camera, 0)
    _step(camera, guide, store, 0, h0 < HIGHEST)
    _select(camera, 1)
    _step(camera, guide, store, 1, s0 <= LOWEST)

    # Cancel: DISP/BACK applies the opening values again.
    with guide.step('DISP/BACK restores both values'):
        count = _editor(camera)['apply_count']
        camera.press('back', until=lambda: _editor(camera)['open'] == 0, description='the editor to close')
        camera.wait_until(lambda: all(_bank(camera)[STORE[axis]] == store.opening[STORE[axis]] for axis in (0, 1)),
                          'stock to hold the opening values', seconds=5)
        assert _editor(camera)['apply_count'] == count + 2, (count, _editor(camera))
        store.check_holds(0, h0)
        store.check_holds(1, s0)
        store.check_rest('cancel')
        store.check_q_slots('cancel')
    reopened = _open_editor(camera, guide)
    with guide.step('Stock reads the opening values back'):
        assert (reopened['highlight'], reopened['shadow']) == (h0, s0), (opened, reopened)

    # Set: HIGHLIGHT one whole step and SHADOW one half step from the opening values, kept with MENU/OK.
    h2 = h0 + 2 if h0 + 2 <= HIGHEST else h0 - 2
    s2 = s0 - 1 if s0 > LOWEST else s0 + 1
    _select(camera, 0)
    for up in _moves(h0, h2):
        _step(camera, guide, store, 0, up)
    _select(camera, 1)
    for up in _moves(s0, s2):
        _step(camera, guide, store, 1, up)
    with guide.step(f'MENU/OK keeps HIGHLIGHT {_text(h2)} and SHADOW {_text(s2)}'):
        count = _editor(camera)['apply_count']
        camera.press('menu_ok', until=lambda: _editor(camera)['open'] == 0, description='the editor to close')
        camera.settle(camera._execution['page_quiet_instructions'])
        assert _editor(camera)['apply_count'] == count, _editor(camera)
        store.check_holds(0, h2)
        store.check_holds(1, s2)
        store.check_rest('SET', (0, 1))
        store.check_q_slots('SET')
    kept = _open_editor(camera, guide)
    with guide.step(f'Stock reads HIGHLIGHT {_text(h2)} and SHADOW {_text(s2)} back'):
        assert (kept['highlight'], kept['shadow']) == (h2, s2), kept

    # Leave the camera as it was: the opening values, kept.
    _select(camera, 0)
    for up in _moves(h2, h0):
        _step(camera, guide, store, 0, up)
    _select(camera, 1)
    for up in _moves(s2, s0):
        _step(camera, guide, store, 1, up)
    with guide.step('MENU/OK keeps the opening values'):
        camera.press('menu_ok', until=lambda: _editor(camera)['open'] == 0, description='the editor to close')
        store.check_holds(0, h0)
        store.check_holds(1, s0)
        store.check_rest('the end')
        store.check_q_slots('the end')
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _keep_axis(camera, guide, axis, up):
    """Open the editor on the mod's row, move one axis one half step and keep it with MENU/OK; returns the value."""
    nav.goto_row(camera, ROW)
    store = _Store(camera)
    opened = _open_editor(camera, guide)
    item = camera.word(camera.mod_address('Focalized_xt3ToneCurveState') + EDITOR_ITEM)
    assert item == camera.mod_address(ITEM), f'the editor opened on the row of {item:#x}, not of {ITEM}'
    _select(camera, axis)
    kept = _step(camera, guide, store, axis, up)
    with guide.step(f'MENU/OK keeps {AXES[axis]} {_text(kept)}'):
        camera.press('menu_ok', until=lambda: _editor(camera)['open'] == 0, description='the editor to close')
    assert kept != _value(opened, axis)

    def held(camera, guide):
        with guide.step(f'Stock holds {AXES[axis]} {_text(kept)} and the other axis as it was'):
            store.check_holds(axis, kept)
            store.check_holds(1 - axis, _value(opened, 1 - axis))
            store.check_rest(AXES[axis], (axis,))
            store.check_q_slots(AXES[axis])
    camera.verify_option(ITEM, axis, held)
    return kept


@needs_built('focalized-ui')
@walkthrough('Keep TONE CURVE HIGHLIGHT, then SHADOW, on the X-S10 Focal page', role='test')
def one_axis_at_a_time(camera, guide):
    _to_tone_curve(camera, guide)
    for axis in (0, 1):
        start = _Store(camera).held(axis)[0]
        up = _key(LOWEST) == start
        _keep_axis(camera, guide, axis, up)
        _keep_axis(camera, guide, axis, not up)
        assert _Store(camera).held(axis)[0] == start, AXES[axis]
    nav.close_page(camera)
    assert camera.focal_health().error == 0


def _word(camera, address):
    return struct.unpack('<I', camera.read(address, 4))[0]


@needs_built('focalized-ui')
@walkthrough('Keys the Focal TONE CURVE editor takes restart AUTO POWER OFF on the X-S10', role='test')
def popup_keeps_power(camera, guide):
    """Each key the editor takes must recreate stock's running inactivity timer (its handle changes): the page
    takes the keys before stock's dispatch, which would otherwise restart the timer."""
    _to_tone_curve(camera, guide)
    store = _Store(camera)
    opened = _open_editor(camera, guide)
    _select(camera, 0)
    with guide.step('AUTO POWER OFF runs while the editor is open'):
        assert _word(camera, UI_IDLE_TIMER), 'stock runs its inactivity timer'
    value = opened['highlight']
    for up in (value < HIGHEST, value >= HIGHEST):
        handle = _word(camera, UI_IDLE_TIMER)
        value = _step(camera, guide, store, 0, up)
        with guide.step(f'{"UP" if up else "DOWN"} restarted AUTO POWER OFF'):
            camera.wait_until(lambda handle=handle: _word(camera, UI_IDLE_TIMER) not in (0, handle),
                              'the key to restart the inactivity timer', seconds=5)
    with guide.step('DISP/BACK restores HIGHLIGHT'):
        camera.press('back', until=lambda: _editor(camera)['open'] == 0, description='the editor to close')
        store.check_holds(0, opened['highlight'])
        store.check_rest('cancel')
        store.check_q_slots('cancel')
    nav.close_page(camera)
    assert camera.focal_health().error == 0

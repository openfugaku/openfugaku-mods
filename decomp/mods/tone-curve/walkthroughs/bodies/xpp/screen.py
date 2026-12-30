"""TONE CURVE on a 24 MP X-Processor Pro body (X-T20, X-T2): the I.Q. row opens the full screen,
LEFT/RIGHT choose HIGHLIGHTS or SHADOWS and every UP/DOWN press applies its value to stock's
HIGHLIGHT TONE or SHADOW TONE at once (the settings bank's byte) and asks stock to rebuild live
view. MENU/OK keeps the values, DISP/BACK restores the ones the screen opened with."""
import struct

from fujimod.walkthroughs import ref, walkthrough

tone_curve = ref(menu='tone_curve_item')
NAMES = ('HIGHLIGHTS', 'SHADOWS')
# The screen's range (XPP_TONE_CURVE_MIN/MAX in both targets' headers), whole steps.
LOW, HIGH = -2, 4
# Bank zero and the byte the stock setter stores for UI_SETP_HIGHLIGHT and UI_SETP_SHADOW
# (current-bank path of the setter's case: X-T20 0xbc87cc / 0xbc89b4 for 0x1ed / 0x1ee,
# `strb` at +0x131 / +0x132; X-T2 0xbce0f0 / 0xbce2dc for 0x215 / 0x216, +0x12c / +0x12d).
SETTING_BYTES = {'xt20-211': (0x114c36c, (0x131, 0x132)),
                 'xt2-441': (0x119287c, (0x12c, 0x12d))}

# tone_curve_xpp.h struct tone_curve_xpp.
FIELDS = ('open', 'selected', 'labelled', 'started', 'value_high', 'value_shadow',
          'initial_high', 'initial_shadow', 'published_high', 'published_shadow',
          'shown_high', 'shown_shadow', 'locked_high', 'locked_shadow',
          'opens', 'keys', 'changes', 'applies', 'flushes', 'skipped', 'refused',
          'relabels', 'redraws', 'oks', 'cancels', 'closes',
          'onscreen', 'owned', 'draws', 'objects', 'leaves', 'halfs', 'passes', 'requests',
          'publishes', 'held')


def unit(camera):
    """Values are in half steps when tone-steps is linked."""
    return 2 if 'tone_steps_xpp_select' in camera.symbols else 1


def state(camera):
    raw = bytes(camera.board.read_memory(camera.symbols['tone_curve'], 4 * len(FIELDS), 0))
    values = dict(zip(FIELDS, struct.unpack('<%di' % len(FIELDS), raw)))
    scale = unit(camera)
    for name in ('value', 'initial', 'published', 'shown'):
        values[name] = (values.pop(name + '_high') / scale, values.pop(name + '_shadow') / scale)
    assert values['refused'] == 0, values
    return values


def stock_bytes(camera):
    base, offsets = SETTING_BYTES[camera.catalog.firmware_id]
    raw = bytes(camera.board.read_memory(base, max(offsets) + 1, 0))
    return tuple(raw[offset] for offset in offsets)


def text(value):
    return f'{value:+g}' if value else '0'


def open_screen(camera, guide):
    camera.return_to_shooting()
    with guide.step(t'Choose {tone_curve.path()}'):
        camera.select_menu_item(tone_curve)
    opens = state(camera)['opens']
    camera.press_and_wait('ok', lambda: state(camera)['open'] and state(camera)['opens'] == opens + 1,
                          'the TONE CURVE screen open')
    with guide.step('TONE CURVE', 'HIGHLIGHTS on the left, SHADOWS on the right.'):
        opened = state(camera)
        assert opened['value'] == opened['initial'] == opened['published'], opened
    return opened


def choose(camera, item):
    if state(camera)['selected'] != item:
        camera.press_and_wait('left' if item == 0 else 'right',
                              lambda: state(camera)['selected'] == item, f'{NAMES[item]} selected')


def press_value(camera, key, item):
    """One UP/DOWN press: the screen's value moves one step, the `ui` task applies it to stock
    and sends stock's REC parameter request."""
    before = state(camera)
    step = 1 / unit(camera)
    expected = before['value'][item] + (step if key == 'up' else -step)

    def applied():
        now = state(camera)
        return (now['value'][item] == expected and now['published'][item] == expected
                and now['applies'] > before['applies'] and now['publishes'] > before['publishes'])

    camera.press_and_wait(key, applied, f'{NAMES[item]} {text(expected)} applied')
    after = state(camera)
    assert after['open'] and after['value'][1 - item] == before['value'][1 - item], after
    return expected


def walk_every_value(camera, guide, item, record):
    """UP to the top, DOWN to the bottom, UP back to 0: every value of the axis, one press at
    a time, each applied to stock's setting byte at once."""
    choose(camera, item)
    start = state(camera)['value'][item]
    assert start == 0, state(camera)
    presses = int((HIGH - start) * unit(camera)) * ['up'] + int((HIGH - LOW) * unit(camera)) * ['down'] \
        + int(-LOW * unit(camera)) * ['up']
    for key in presses:
        value = press_value(camera, key, item)
        stored = stock_bytes(camera)[item]
        with guide.step(f'{NAMES[item]} {text(value)}'):
            # One stock byte per value, the same each time the value comes back.
            assert record.setdefault(value, stored) == stored, (value, stored, record)
    values = sorted(record)
    assert values == [v / unit(camera) for v in range(LOW * unit(camera), HIGH * unit(camera) + 1)], values
    # A half step keeps stock's byte of the whole value beside it, toward zero (tone-steps).
    whole = {value: stored for value, stored in record.items() if value == int(value)}
    assert len(set(whole.values())) == len(whole), record
    assert all(stored == whole[int(value)] for value, stored in record.items()), record


def keep(camera, guide, item, value, record):
    """UP/DOWN to value, then MENU/OK keeps it and returns to the I.Q. list."""
    choose(camera, item)
    while state(camera)['value'][item] != value:
        press_value(camera, 'up' if state(camera)['value'][item] < value else 'down', item)
    oks = state(camera)['oks']
    camera.press_and_wait('menu', lambda: not state(camera)['open'] and state(camera)['oks'] == oks + 1,
                          'TONE CURVE kept with MENU/OK')
    with guide.step(f'Press MENU/OK to keep {NAMES[item]} {text(value)}'):
        kept = state(camera)
        assert kept['published'][item] == value and kept['shown'][item] == value, kept
        assert stock_bytes(camera)[item] == record[value], (stock_bytes(camera), record)


def cancel(camera, guide, item, record):
    """A change, then DISP/BACK: the opening value is restored in stock."""
    opened = state(camera)
    before = stock_bytes(camera)
    choose(camera, item)
    key = 'down' if opened['value'][item] > LOW else 'up'
    changed = press_value(camera, key, item)
    assert stock_bytes(camera)[item] == record[changed]
    cancels = state(camera)['cancels']

    def restored():
        now = state(camera)
        return (not now['open'] and now['cancels'] == cancels + 1
                and now['published'] == opened['initial'] and stock_bytes(camera) == before)

    camera.press_and_wait('back', restored, 'TONE CURVE canceled with DISP/BACK')
    with guide.step(f'Press DISP/BACK to leave {NAMES[item]} at {text(opened["initial"][item])}'):
        assert state(camera)['shown'] == opened['initial'], state(camera)


def _axis(item):
    @walkthrough(f'Set every {NAMES[item]} value')
    def run(camera, guide):
        record = {}
        open_screen(camera, guide)
        walk_every_value(camera, guide, item, record)
        keep(camera, guide, item, 1, record)
        reopened = open_screen(camera, guide)
        assert reopened['initial'][item] == 1, reopened
        keep(camera, guide, item, 0, record)
        open_screen(camera, guide)
        cancel(camera, guide, item, record)
        guide.report['tone_curve'] = {NAMES[item]: {text(value): stored for value, stored in sorted(record.items())}}
    run.walkthrough_factory = True
    return run


highlights = _axis(0)
shadows = _axis(1)

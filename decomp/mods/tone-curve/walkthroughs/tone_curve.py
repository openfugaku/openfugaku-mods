"""TONE CURVE: every HIGHLIGHTS and SHADOWS value set through native input and
applied to the stock HIGHLIGHT TONE and SHADOW TONE settings on each press,
with live view following; MENU/OK keeps the values and DISP/BACK restores
the ones the screen opened with."""
from tools.walkthroughs.card_json import card_json
from contextlib import nullcontext
from io import BytesIO
from pathlib import Path
import struct

import numpy as np
from PIL import Image
from emulator.viewer.menu_rows import row_statuses
from fujimod.walkthroughs import ref, walkthrough
from tools import stock_facts
from tools.walkthroughs.per_theme import for_each_theme
from tools.walkthroughs.target import firmware_id, stock_menus, stock_setting_ids
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.live_view_displays import over_each_display
from tools.walkthroughs.text_entry import drawn_texts, shown_texts
from tools.walkthroughs.menu_labels import open_value, select_reference

tone_curve = ref(menu='tone_curve_item')
NAMES = ('HIGHLIGHTS', 'SHADOWS')
# ui_input_settings.rec_hight_light / rec_shadow hold the stock option index,
# +2 .. -2 as 0 .. 4, at the X70's offsets unless the body's located layout
# moves them (ui-input-settings-layout.generated.json).
INPUT_FIELDS = (0x644, 0x648)


def input_fields(firmware):
    path = stock_facts.ledger_file(firmware, 'ui-input-settings-layout.generated.json')
    if not path.exists():
        return INPUT_FIELDS
    fields = card_json(path.read_text())['fields']
    return tuple(int(fields[name]['offset'], 0) for name in ('rec_hight_light', 'rec_shadow'))
# Profile image zero and the (byte offset, shift) ui_profile_setting_read
# reads for UI_SETP_HIGHLIGHT and UI_SETP_SHADOW: X70 whole bytes,
# EXR II bits 5..7.
# X-E2 reads the profile-zero fields at 0x8a65e0 and 0x8a6640 with the
# shared profile base loaded from 0x8a5c04. X-E2S uses 0x8a6498 and 0x8a64f8.
# The X100T's custom_index 7 (current) read is whole bytes at 0xc97ae4+0xef
# and +0xee (ui_profile_setting_read 0x8a35b8, cases 0x1a6/0x1a7).
INTERCHANGEABLE_TONE_FIELDS = ((0x53, 5), (0x35, 5))
PROFILE = {'x70-110': (0xc9bef0, ((0xe4, 0), (0xe5, 0))),
           'xe2-411': (0xcb67a0, INTERCHANGEABLE_TONE_FIELDS),
           'xe2s-111': (0xcbd040, INTERCHANGEABLE_TONE_FIELDS),
           'x100t-111': (0xc97ae4, ((0xef, 0), (0xee, 0)))}
# frame_policy's UI hold byte, the offset stock's UI loop tests
# (ui_record_dispatch_loop_candidate +0x4c; tone-curve generate.py).
HOLD_OFFSET = {'x70-110': 0x605c, 'xe2-411': 0x5854, 'xe2s-111': 0x5854,
               'x100t-111': 0x5854}
TICKS_PER_SECOND = 12_000_000
# Read while the factory loads; guide steps run without the target context.
def shadow_key(firmware, pointer):
    """The SHOOTING MENU row key whose stock node edits SHADOW TONE."""
    menus = stock_menus(firmware).nodes
    shadow = stock_setting_ids(firmware)['UI_SETP_SHADOW']
    return next(row['key'] for row in menus[pointer]['rows']
                if row['child'] in menus and menus[row['child']]['setting'] == shadow)
# Live view is sampled this often after a press, up to LIVE_LIMIT seconds.
LIVE_STEP, LIVE_LIMIT = 0.1, 2.0
# Screenshot pixels between the two scales, below the names: nothing is
# drawn there (tone_curve.c draw), so they are live view.
LIVE_PATCH = (244, 100, 446, 425)
# Mean absolute luma difference (0..255) that counts as a changed frame, and
# the largest that counts as the same picture.
CHANGED, SAME = 0.5, 0.25


FIELDS = ('open', 'selected', 'high', 'shadow', 'initial_high', 'initial_shadow',
          'published_high', 'published_shadow', 'pending', 'draws', 'keys', 'applies',
          'previews', 'publishes', 'oks', 'cancels', 'overlaps', 'held_keys', 'busy_keys', 'deferred',
          'refused', 'status_high', 'status_shadow', 'locked_high', 'locked_shadow')


def state(camera):
    """tone_curve.h struct tone_curve_state."""
    raw = bytes(camera.board.read_memory(camera.symbols['tone_curve'], 4 * len(FIELDS), 0))
    values = dict(zip(FIELDS, struct.unpack('<%di' % len(FIELDS), raw)))
    values['value'] = (values.pop('high')/2, values.pop('shadow')/2)
    values['initial'] = (values.pop('initial_high')/2, values.pop('initial_shadow')/2)
    values['published'] = (values.pop('published_high')/2, values.pop('published_shadow')/2)
    # Never a publication while stock's hold is set, never a refused one.
    assert values['overlaps'] == 0 and values['refused'] == 0, values
    return values


def stock(camera):
    """The input settings live view is published from, as values (option
    index +2 .. -2 as 0 .. 4)."""
    base = camera.symbols['ui_input_settings']
    fields = input_fields(camera.catalog.firmware_id)
    fallback = tuple(2 - camera.word(base + field) for field in fields)
    # Live extension state is separate from the stock input fields. The
    # tone-steps mod is not built on every body (e.g. the X100T lacks
    # s53c_apply_processing_request), so its live-keys symbol is absent.
    if 'tone_steps_live_keys' in camera.symbols:
        keys = tuple(camera.word(camera.symbols['tone_steps_live_keys']+4*i) for i in range(2))
        added = (1.5, .5, -.5, -1.5, 2.5, 3, 3.5, 4)
        return tuple(added[key-6] if 6<=key<6+len(added) else value
                     for key, value in zip(keys, fallback))
    return fallback


def option(value):
    """The stock option index under a value: +2 for anything past it."""
    return 0 if value > 2 else 2 - int(value)


def profile(camera):
    """The saved profile bytes (option index), written only on MENU/OK."""
    base, fields = PROFILE[camera.catalog.firmware_id]
    raw = bytes(camera.board.read_memory(base, 0x100, 0))
    return tuple(raw[offset] >> shift for offset, shift in fields)


def patch(png):
    with Image.open(BytesIO(png)) as image:
        return np.asarray(image.convert('L').crop(LIVE_PATCH), dtype=float)


def live_tone(camera):
    """Whether live view shows tone: the board declares sensor radiometry.
    Without it (the X-E2S) live view is a post-ISP fixture that no stock
    setting changes, so pictures prove nothing and are not compared."""
    return 'radiometry' in camera.board.profile.board.get('capture_color', {})


def live(camera):
    return patch(camera._capture(allow_selection_change=True).png())


def difference(a, b):
    return float(np.abs(a - b).mean())


def settle(camera, seconds, description):
    tick = camera.board.virtual_ticks + int(seconds * TICKS_PER_SECOND)
    camera.wait_until(lambda: camera.board.virtual_ticks >= tick, description,
                      seconds=seconds + 1, until_tick=tick, track_frames=False)


def wait_live_still(camera, description):
    """Sample live view until two samples agree (the last change has landed)."""
    frame = live(camera)
    for _ in range(int(LIVE_LIMIT / LIVE_STEP)):
        settle(camera, LIVE_STEP, description)
        following = live(camera)
        if difference(frame, following) <= SAME:
            return following
        frame = following
    raise AssertionError(description + ': live view did not settle')


def press_now(camera, name):
    """Press and release a key through the remote as a person would, without
    the harness's wait for stock's recording-parameter gate, so the press can
    land while a publication is outstanding."""
    if not hasattr(camera, '_remote'):
        # Native-menu cameras (X-E2S, X100T) have no board remote; their contact
        # pulse waits only for stock's input readiness, as the X70 remote's does.
        # (They now have _key_control too, so test for the remote itself.)
        camera._record_key_contact(name)
        return
    from fujimod.remote import control
    control_id = camera._key_control(name)
    remote = camera._remote().blocking
    reference = control(control_id)
    deadline = camera.board.virtual_ticks + 3 * TICKS_PER_SECOND
    remote.wait_until_ready(deadline=deadline, control=reference)
    camera.guide.input(camera._presentation(control_id), True, camera._seconds())
    remote.set_input(reference, 'pressed', deadline=deadline)
    camera.guide.input(camera._presentation(control_id), False, camera._seconds())
    remote.set_input(reference, 'released', deadline=deadline)


def wait_idle(camera, *, track_frames=True):
    """The screen's last publication done and acknowledged."""
    camera.wait_until(lambda: not state(camera)['pending'] and
                      state(camera)['published'] == stock(camera) and not hold(camera),
                      'TONE CURVE publication acknowledged', track_frames=track_frames)


def wait_published(camera, description):
    """Wait for the previewed value to reach live view and stock's hold to clear."""
    for _ in range(int(LIVE_LIMIT / LIVE_STEP) + 1):
        if (not state(camera)['pending'] and
                state(camera)['published'] == stock(camera) and not hold(camera)):
            return
        settle(camera, LIVE_STEP, description)
    raise AssertionError(description + ': the publication did not settle')


def hold(camera):
    """Stock's UI hold during a publication."""
    offset = HOLD_OFFSET[camera.catalog.firmware_id]
    return bool(camera.board.read_memory(camera.symbols['frame_policy'] + offset, 1, 0)[0])


def text(value):
    return f'{value:+g}' if value else '0'


def row_value(values):
    return 'H%s S%s' % tuple(text(v) for v in values)


def wait_screen(camera, is_open, *, track_frames=True):
    camera.wait_until(lambda: bool(state(camera)['open']) == is_open,
                      'TONE CURVE screen ' + ('open' if is_open else 'closed'),
                      track_frames=track_frames)


def assert_drawn(camera, expected):
    camera.wait_until(lambda: expected in drawn_texts(camera), 'drawn text ' + expected)


def menu_texts(camera):
    """The SHOOTING MENU's drawn texts: Focalized UI draws its focused row's
    label and value itself, while stock draws resource objects."""
    return shown_texts(camera)


def assert_menu_text(camera, expected):
    camera.wait_until(lambda: expected in menu_texts(camera), 'drawn text ' + expected)


def assert_parent(camera, expected):
    """Sample the first return frame before selection can repaint the parent."""
    # The X-E2S reports the menu open before stock draws its list and fills
    # the row statuses.
    camera.wait_until(lambda: menu_texts(camera), 'first SHOOTING MENU frame')
    menu = camera.menu()
    assert menu['pointer'] == camera.symbols['ui_shooting_menu_node'], menu
    statuses = row_statuses(menu)
    # TONE CURVE stands in for both tone rows: stock SHADOW TONE is hidden
    # (status 3). Its key is the body's (X70 0x1e, X100T 0x1d).
    assert statuses[shadow_key(camera.catalog.firmware_id, menu['pointer'])] == 3, statuses
    # The mod rows' text lands a frame after the first return frame (the one
    # extra redraw lib/menu posts); wait for it without repainting anything.
    camera.wait_until(lambda: row_value(expected) in menu_texts(camera), 'drawn text ' + row_value(expected))
    texts = menu_texts(camera)
    assert not any(text == 'SHADOW' or 'SHADOW TONE' in text for text in texts), texts


def open_screen(camera):
    # MENU/OK's commit holds stock's input gate until the REC display resumes;
    # a half-press ends that settle so MENU opens the screen again. The
    # screen's own step photographs the result, so the press takes no frame.
    camera.half_press_shutter(capture=False)
    open_value(camera, tone_curve)
    wait_screen(camera, True)
    assert state(camera)['value'] == stock(camera) == state(camera)['initial']


def choose(camera, item):
    camera.press('left' if item == 0 else 'right', navigation=True)
    assert state(camera)['selected'] == item


def card_still(guide, still):
    """A walkthrough marks one still step for its documentation card: the
    first photographed value; later values are photographed but not marked."""
    return still and 'still' not in guide.report


def step_value(camera, guide, item, key, record, *, still=True, live_check=True, step=True):
    """One UP/DOWN press: the input setting and live view follow at once;
    the saved profile does not. `still` photographs the value (a value sweep
    never marks the guide's one documentation still); a hero
    that shows every value takes one per value instead of one per press, and
    skips the repeated live-view sampling for values it does not photograph."""
    before_stock, before_live = stock(camera), record['frame']
    start = camera.board.virtual_ticks
    # A photographed value takes the press's own frame; a value shown without
    # a still does not need a second screenshot of the same screen, and a live
    # check reads the frame it samples.
    camera.press(key, capture=still)
    expected = list(before_stock)
    expected[item] = state(camera)['value'][item]
    value = expected[item]
    assert value != before_stock[item], (key, before_stock)
    # Previewed by the press itself: the input setting holds the new value
    # when the press has been handled; the saved profile keeps the old one.
    assert stock(camera) == tuple(expected), (stock(camera), expected)
    assert profile(camera) == record['profile'], (profile(camera), record['profile'])
    assert state(camera)['open'], 'the screen stays open while values apply'
    if not live_check:
        with guide.step(f'{NAMES[item]} {text(value)}', still=card_still(guide, still)) if step else nullcontext():
            assert_drawn(camera, text(value))
        return
    wait_published(camera, f'live view after {key}')
    elapsed = (camera.board.virtual_ticks - start) / TICKS_PER_SECOND
    # A photographed value samples until two live frames agree; a value whose
    # change wait already settled reads that frame once.
    frame = (wait_live_still(camera, f'live view settles after {key}')
             if still else live(camera))
    record['frame'] = frame
    record['presses'].append(dict(key=key, value=value, stock=list(expected),
                                  live_change=difference(frame, before_live),
                                  seconds_to_live_change=round(elapsed, 3),
                                  patch_mean=float(frame.mean())))
    assert not live_tone(camera) or difference(frame, before_live) > CHANGED, \
        (key, value, difference(frame, before_live))
    with guide.step(f'{NAMES[item]} {text(value)}', still=card_still(guide, still)) if step else nullcontext():
        assert_drawn(camera, text(value))
    record['frames'].setdefault(value, frame)


@walkthrough('Choose SHOOTING MENU > TONE CURVE')
def tone_curve_screen(camera, guide):
    with guide.step(t'Choose {tone_curve.path()}'):
        row = select_reference(camera, tone_curve)
        assert_menu_text(camera, 'TONE CURVE')
        assert_menu_text(camera, row_value(stock(camera)))
    menu_page = live(camera)
    open_value(camera, tone_curve, row=row)
    wait_screen(camera, True)
    # Themes redraw the menu page at different speeds (CUPERTINO with FILM
    # BORDERS' extra menu row presents the screen 0.4 s after it opens): wait
    # for the menu page to leave the live view patch and the frame to settle
    # before the step, which takes its screenshot as it begins.
    for _ in range(int(LIVE_LIMIT / LIVE_STEP)):
        if difference(live(camera), menu_page) > 8:
            break
        settle(camera, LIVE_STEP, 'the menu page replaced by live view')
    else:
        raise AssertionError('the menu page stayed over live view')
    wait_live_still(camera, 'the TONE CURVE screen presented')
    with guide.step('TONE CURVE', 'HIGHLIGHTS on the left, SHADOWS on the right.'):
        assert state(camera)['value'] == stock(camera)
        for name in NAMES:
            assert_drawn(camera, name)
    # The screen leaves live view untinted between its scales: the same pixels
    # in shooting view, after BACK, match.
    screen = live(camera)
    camera.press('back', navigation=True)
    wait_screen(camera, False)
    camera.return_to_shooting()
    shooting = live(camera)
    error = difference(screen, shooting)
    guide.report['live_view_patch'] = dict(box=LIVE_PATCH, live_mean=float(shooting.mean()),
                                           screen_mean=float(screen.mean()), mean_error=error)
    assert shooting.mean() > 40, guide.report['live_view_patch']
    assert error < 8, guide.report['live_view_patch']
    open_value(camera, tone_curve)
    wait_screen(camera, True)


def every_value(camera, guide, item):
    """UP to +4, DOWN to -2, UP back to the opening value: every value, one
    press at a time, each applied and shown in live view."""
    choose(camera, item)
    opening = stock(camera)
    record = dict(frame=wait_live_still(camera, 'live view as the screen opens'),
                  frames={}, presses=[], profile=profile(camera))
    record['frames'][opening[item]] = record['frame']
    before = state(camera)
    keys = ['up'] * int(2*(4 - opening[item])) + ['down'] * 12 + ['up'] * int(2*(opening[item] + 2))
    for key in keys:
        step_value(camera, guide, item, key, record)
    after = state(camera)
    assert after['applies'] == before['applies'], 'MENU/OK alone applies'
    assert after['previews'] == before['previews'] + len(keys)
    assert after['publishes'] == before['publishes'] + len(keys)
    values = sorted(record['frames'])
    assert values == [-2, -1.5, -1, -.5, 0, .5, 1, 1.5, 2, 2.5, 3, 3.5, 4], values
    steps = {text(a) + '..' + text(b): difference(record['frames'][a], record['frames'][b])
             for a, b in zip(values, values[1:])}
    guide.report.setdefault('live_view', {})[NAMES[item]] = dict(presses=record['presses'],
                                                                  steps=steps, tone=live_tone(camera))
    # Thirteen distinct pictures, one per value.
    assert not live_tone(camera) or min(steps.values()) > CHANGED, steps


def set_and_keep(camera, guide, item, value):
    """Press UP/DOWN to value; MENU/OK keeps it."""
    opening = stock(camera)
    choose(camera, item)
    while state(camera)['value'][item] != value:
        camera.press('up' if state(camera)['value'][item] < value else 'down')
    expected = list(opening)
    expected[item] = value
    assert stock(camera) == tuple(expected)
    assert profile(camera) == tuple(option(v) for v in opening), 'saved only on MENU/OK'
    with guide.step(f'{NAMES[item]} {text(value)}', 'Press MENU/OK to keep it.'):
        assert_drawn(camera, text(value))
    oks = state(camera)['oks']
    camera.press('menu')
    wait_screen(camera, False)
    camera.wait_until(camera.menu_is_open, 'SHOOTING MENU after MENU/OK')
    assert state(camera)['oks'] == oks + 1
    assert stock(camera) == tuple(expected), (stock(camera), expected)
    assert profile(camera) == tuple(option(v) for v in expected), (profile(camera), expected)
    with guide.step(f'TONE CURVE {row_value(expected)}'):
        assert_parent(camera, expected)
        assert_menu_text(camera, row_value(expected))


@walkthrough('Set every HIGHLIGHTS value', start_from=tone_curve_screen)
def highlights(camera, guide):
    every_value(camera, guide, 0)
    set_and_keep(camera, guide, 0, 1)
    open_screen(camera)
    set_and_keep(camera, guide, 0, 4)
    open_screen(camera)
    set_and_keep(camera, guide, 0, 0)


@walkthrough('Set every SHADOWS value', start_from=tone_curve_screen)
def shadows(camera, guide):
    every_value(camera, guide, 1)
    set_and_keep(camera, guide, 1, -1)
    open_screen(camera)
    set_and_keep(camera, guide, 1, 3.5)
    open_screen(camera)
    set_and_keep(camera, guide, 1, 0)


@walkthrough('Cancel TONE CURVE changes', start_from=tone_curve_screen)
def cancel(camera, guide):
    before, before_profile = stock(camera), profile(camera)
    # The first opening's live view can differ from every later one with the
    # same settings (X100T 1.11: 4 levels darker, before any change). The
    # reference is the picture after one plain DISP/BACK round trip.
    camera.press('back')
    wait_screen(camera, False)
    camera.wait_until(camera.menu_is_open, 'SHOOTING MENU after DISP/BACK')
    open_screen(camera)
    opening = wait_live_still(camera, 'live view as the screen opens again')
    cancels = state(camera)['cancels']
    choose(camera, 0)
    while state(camera)['value'][0] < 2:
        camera.press('up')
    choose(camera, 1)
    while state(camera)['value'][1] > -2:
        camera.press('down')
    changed = wait_live_still(camera, 'live view after HIGHLIGHTS +2, SHADOWS -2')
    with guide.step('HIGHLIGHTS +2, SHADOWS -2'):
        assert stock(camera) == (2, -2), stock(camera)
        assert profile(camera) == before_profile, profile(camera)
        assert not live_tone(camera) or difference(changed, opening) > CHANGED
    camera.press('back')
    wait_screen(camera, False)
    camera.wait_until(camera.menu_is_open, 'SHOOTING MENU after DISP/BACK')
    with guide.step('Press DISP/BACK to leave without changes'):
        assert_parent(camera, before)
        assert state(camera)['cancels'] == cancels + 1
        assert stock(camera) == before and profile(camera) == before_profile
        key = camera.inventory.items[camera.symbols['tone_curve_item']]['key']
        menu = camera.menu()
        assert menu['selected_item']['value'] == key, menu['selected_item']
        assert_menu_text(camera, row_value(before))
    # Live view is back to the picture the screen opened with, once stock's
    # return from SHOOTING MENU has published the restored settings.
    open_screen(camera)
    restored = wait_live_still(camera, 'live view after DISP/BACK')
    guide.report['cancel_live_view'] = dict(changed=difference(changed, opening),
                                            restored=difference(restored, opening))
    assert difference(restored, opening) <= SAME, guide.report['cancel_live_view']


@walkthrough('Press UP and DOWN quickly', start_from=tone_curve_screen)
def rapid(camera, guide):
    """Presses as fast as the remote accepts them: every one previewed, no
    publication made with stock's hold set, and live view ends on the last
    values. (Presses inside one publication: tests/test_screen.py;
    the remote cannot press that fast.)"""
    choose(camera, 0)
    references = {}
    for key in ('up', 'up', 'down', 'down'):
        camera.press(key)
        wait_idle(camera)
        references.setdefault(stock(camera)[0], wait_live_still(camera, 'reference picture'))
    assert stock(camera) == (0, 0)
    before = state(camera)
    for key in ('up', 'up', 'down', 'up'):
        press_now(camera, key)
    wait_idle(camera)
    after = state(camera)
    final = wait_live_still(camera, 'live view after quick presses')
    guide.report['rapid'] = dict(held_keys=after['held_keys'] - before['held_keys'],
                                 busy_keys=after['busy_keys'] - before['busy_keys'],
                                 publishes=after['publishes'] - before['publishes'],
                                 final_difference=difference(final, references[1]))
    with guide.step('HIGHLIGHTS +1'):
        assert stock(camera) == (1, 0), stock(camera)
        assert profile(camera) == (2, 2), profile(camera)
        assert_drawn(camera, '+1')
    assert after['previews'] == before['previews'] + 4
    assert 1 <= guide.report['rapid']['publishes'] <= 4, guide.report['rapid']
    assert after['published'] == (1, 0)
    assert difference(final, references[1]) <= SAME, guide.report['rapid']


@walkthrough('Press MENU/OK right after a change', start_from=tone_curve_screen)
def ok_after_change(camera, guide):
    """MENU/OK as soon as the remote accepts it after UP: SHOOTING MENU with
    the value kept. (MENU/OK during an outstanding publication:
    tests/test_screen.py.)"""
    choose(camera, 1)
    before = state(camera)
    press_now(camera, 'up')
    press_now(camera, 'menu')
    camera.wait_until(camera.menu_is_open, 'SHOOTING MENU after MENU/OK', seconds=5)
    after = state(camera)
    guide.report['ok_after_change'] = dict(
        deferred=after['deferred'] - before['deferred'], busy_keys=after['busy_keys'] - before['busy_keys'])
    assert not after['open']
    assert after['oks'] == before['oks'] + 1
    assert stock(camera) == (0, .5) and profile(camera) == (2, 2), (stock(camera), profile(camera))
    with guide.step('TONE CURVE H0 S+0.5'):
        assert_parent(camera, (0, .5))
        assert_drawn(camera, 'H0 S+0.5')


@walkthrough('Turn the camera off with TONE CURVE open', start_from=tone_curve_screen)
def power_off(camera, guide):
    """A previewed value is not saved: POWER off with the screen open and
    no MENU/OK, then on again, gives the values from before."""
    before, before_profile = stock(camera), profile(camera)
    choose(camera, 0)
    while state(camera)['value'][0] < 2:
        camera.press('up')
    choose(camera, 1)
    while state(camera)['value'][1] > -1:
        camera.press('down')
    wait_idle(camera)
    with guide.step('HIGHLIGHTS +2, SHADOWS -1'):
        assert stock(camera) == (2, -1), stock(camera)
        assert profile(camera) == before_profile, profile(camera)
    with guide.fixture('Turn POWER off, then cold boot with the same SD and NAND media'):
        camera.power_cycle()
    camera.wait_until(lambda: stock(camera) == before, 'tone settings after restarting', seconds=15)
    assert profile(camera) == before_profile, profile(camera)
    with guide.step(f'TONE CURVE {row_value(before)} after restarting'):
        select_reference(camera, tone_curve)
        assert_menu_text(camera, row_value(before))


# g_00c9bef0[0] bytes for UI_SETP_FUNCLOCK_KIND, _Q_MENU and _REC_MENU.
FUNCLOCK_BYTES = (0x70, 0x87, 0x88)
IMAGE_SIZE = 0x170c   # struct backup_image
PROFILE_STORE = 0xd08358   # profile_parameter_state
AVAILABLE, LOCKED = 0, 2


def forget_statuses(camera):
    """-1 until the row callbacks ask stock again."""
    offset = 4 * FIELDS.index('status_high')
    camera.board.write_memory(camera.symbols['tone_curve'] + offset, struct.pack('<2i', -1, -1), 0)


def statuses(camera):
    s = state(camera)
    return s['status_high'], s['status_shadow']


def function_lock(camera, guide):
    """Stock's real availability on a booted camera with the SHOOTING MENU
    function lock set: stock does not open SHOOTING MENU, so TONE CURVE
    cannot be reached; the Q tiles answer as stock Q (HIGHLIGHT TONE locked,
    SHADOW TONE not: stock skips its row-query lock in Q)."""
    camera.return_to_shooting()
    before, before_profile = stock(camera), profile(camera)
    base = camera.symbols['g_00c9bef0']
    with guide.fixture('Set FUNCTION LOCK to the SHOOTING MENU in the profile and every copy stock '
                       'restores it from; no X70 1.10 menu sets it'):
        # The system backup store every stock profile write re-reads first
        # (profile_parameter_state, ui_backup_read_body -> profile_export_bytes,
        # same byte offsets), both active images, the saved image g_00be0a00
        # and the saved body g_00cc8840.
        images = (PROFILE_STORE, base, base + IMAGE_SIZE, 0xbe0a00)
        for offset, value in zip(FUNCLOCK_BYTES, (2, 1, 0)):   # selected; Q free; SHOOTING MENU locked
            for image in images:
                camera.board.write_memory(image + offset, bytes([value]), 0)
            camera.board.write_memory(0xcc8840 + offset - 0x10, bytes([value]), 0)
    # Stock refuses SHOOTING MENU itself under this lock, so TONE CURVE
    # cannot be reached; if a menu opens, it is not SHOOTING MENU.
    camera.press('menu', navigation=True, capture=False)
    settle(camera, 0.5, 'MENU under FUNCTION LOCK')
    shooting = camera.symbols['ui_shooting_menu_node']
    guide.report['function_lock_menu'] = dict(open=bool(camera.menu_is_open()),
                                              node=hex(camera.word(camera.symbols['menu_cursor'])))
    assert not (camera.menu_is_open() and camera.word(camera.symbols['menu_cursor']) == shooting), \
        guide.report['function_lock_menu']
    assert not state(camera)['open']
    assert stock(camera) == before and profile(camera) == before_profile
    camera.return_to_shooting()
    forget_statuses(camera)
    camera.press('q')
    with guide.step('Q menu under FUNCTION LOCK'):
        camera.wait_until(lambda: statuses(camera) == (LOCKED, AVAILABLE), 'Q tile availability')


# The X-E2S getter answers 0 for every FUNCLOCK setting: it has no function lock.
if firmware_id() == 'x70-110':
    function_lock = walkthrough('TONE CURVE under FUNCTION LOCK')(function_lock)
else:
    del function_lock

for_each_theme(tone_curve_screen)

@card_files({'FUJIMOD/SETTINGS.JSN': b'{"menu":{"style":"stock"}}'})
@walkthrough('Open TONE CURVE over each shooting display', role='test')
def display_levels(camera, guide):
    """X-E2S camera report (issue 2996): over live view without information,
    over the information panel and in the viewfinder, the screen was drawn on
    top of stock's shooting display instead of replacing it."""
    def open_screen():
        select_reference(camera, tone_curve)
        camera.press('ok', navigation=True, capture=False)
        wait_screen(camera, True)
        for name in NAMES:
            assert_drawn(camera, name)

    def close_screen():
        camera.press('back')
        wait_screen(camera, False)

    over_each_display(camera, guide, 'TONE CURVE', open_screen, close_screen)

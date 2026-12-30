"""FOCUS BKT through native input: FOCUS BKT is a mode after DR BKT in the
DRIVE button's screen and no choice of Q's DRIVE tile, the SHOOTING MENU row appears while it is chosen, every FRAMES, STEP
and INTERVAL choice is applied and saved, and one shutter press takes the
chosen frames with the lens stepping toward infinity, in M and in AF-S;
in MODE AUTO the shooting display asks for the nearest and the farthest
point, each set with MENU/OK, then shows READY, and one press shoots the
frames between; AF-S takes one frame."""
import contextlib
import json
import re
from io import BytesIO

import numpy as np
from PIL import Image

from emulator.viewer.menu_rows import row_statuses
from fujimod.emulator import registers
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.developed_effects import settle_exposure
from tools.walkthroughs.fixtures import card_files, movie_recording_inputs, sd_card_transfer, still_capture_inputs
from tools.walkthroughs.framing.quick import _dial_to
from tools.walkthroughs.framing.outcomes import commit_menu_choice, manual_focus
from tools.walkthroughs.menu_labels import open_value, select_reference
from tools.walkthroughs.movies import avc_state, card_movie_paths, press_movie_button, saved_movie
from tools.walkthroughs.navigation import select_value
from tools.walkthroughs import saved_settings
from emulator.viewer.probe_table import ProbeTable

HIDDEN = 3              # native item status of a hidden row
SETTINGS = 'FUJIMOD/SETTINGS.JSN'
FEATURE_KEY = 420
TAKE_UP_MAX = 10  # lens units


def step_units(step):
    return 5 * step + 5  # focus_bkt.c STEP_UNITS


CONT_MODE = 0x10        # ui_input_settings DRIVE mode
FOCUS_MODE = 0x54       # ui_input_settings focus mode, 0 = M
STILL_IMAGE, CONTINUOUS = 0, 1
# Q DRIVE choices: STILL, CONT, AE, ISO, FILM, WB, DR BKT, then stock's ADV.
# rows: each stock choice, its name and the DRIVE mode it leaves (ADV. rows
# keep STILL IMAGE's 0 and set stock's ADV. mode). The Q dial does not reach
# the third ADV. row (choice 9) in the emulator.
BKT_CHOICES = {2: ('AE BKT', 4), 3: ('ISO BKT', 8), 4: ('FILM SIMULATION BKT', 5),
               5: ('WHITE BALANCE BKT', 9), 6: ('DYNAMIC RANGE BKT', 6)}
ADV_CHOICES = {7: ('the first ADV. row', 0), 8: ('the second ADV. row', 0)}
DRIVE_ITEM = 'qfn_stock_drive'
Q_TILE = (2, 4)
LENS_POSITION = 0xcaf1b0  # s16 Lx focus-position cache
DEFAULTS = dict(enabled=False, frames=10, step=5, interval=0, mode=0)
MANUAL, AUTO = 0, 1
COMPLETE, INTERRUPTED, ABANDONED = 1, 3, 4  # FM_focusBkt_stop: 1 + enum FM_PictureSeriesEnd
TICKS = 12_000_000      # of the emulator's clock, per second
# FRAMES lists 1 to 100; these cover both ends, every digit count and the
# counts a press is shot with below.
FRAME_CHOICES = (1, 2, 3, 9, 10, 99, 100)


def lens_position(camera):
    raw = camera.word(LENS_POSITION) & 0xffff
    return raw - 0x10000 if raw & 0x8000 else raw


def infinity(camera):
    """The lens position stock's MF distance bar calls infinity."""
    from emulator.testbed.guest_calls import guest_call
    value = guest_call(camera.board, camera.symbols['FM_Focus_infinity']) & 0xffffffff
    return value - (1 << 32) if value >> 31 else value


def leave_guide(camera):
    """The shooting display with MENU/OK free for the menu: on the guide's
    screens before READY it sets a point in manual focus, so set the points
    to reach READY."""
    camera.return_to_shooting()
    manual = lambda: camera.word(camera.symbols['ui_input_settings'] + FOCUS_MODE) == 0
    while manual() and (step := camera.word(camera.symbols['FM_focusBkt_guide'])) in (1, 2):
        camera.press('menu')
        camera.wait_until(lambda: camera.word(camera.symbols['FM_focusBkt_guide']) != step,
                          'next guide screen', seconds=15)


def shooting_menu(camera):
    leave_guide(camera)
    camera.shooting_menu()


def row_status(camera):
    shooting_menu(camera)
    menu = camera.menu()
    statuses = row_statuses(menu)
    camera.return_to_shooting()
    return statuses.get(camera.inventory.items[camera.symbols['focus_bkt_setting_item']]['key'], HIDDEN)


def saved(camera, key, value, symbol):
    """The applied value is live at once and reaches SETTINGS.JSN."""
    live = camera.word(camera.symbols[symbol])
    assert live == int(value), (symbol, live, value)

    def ready():
        document = saved_settings.saved(camera)
        if not isinstance(document, dict):
            return False
        return document.get('focus_bkt', {}).get(key, DEFAULTS[key]) == value
    camera.wait_until(ready, f'{SETTINGS} focus_bkt.{key} = {value}', seconds=15)


def choose(camera, guide, item, option, label, key, value, symbol):
    """Open the row and choose the option at row position `option`, as
    stock's menu numbers them from 0: the shortest way round the list, which
    wraps (FRAMES has 100 options)."""
    reference = ref(menu=item)
    leave_guide(camera)
    with guide.step(t'Choose {reference.path()}'):
        row = select_reference(camera, reference)
    open_value(camera, reference, row=row)
    with guide.step(f'Choose {label}'):
        select_value(camera, option)
    commit_menu_choice(camera)
    saved(camera, key, value, symbol)


def drive_state(camera):
    return (camera.word(camera.symbols['FM_focusBkt_enabled']),
            camera.word(camera.symbols['ui_input_settings'] + CONT_MODE))


def choose_drive(camera, guide, label, choice, enabled, mode):
    """Turn the Q DRIVE tile to its `choice`, accept it, and check FOCUS BKT
    and stock DRIVE."""
    camera.return_to_shooting()
    with guide.step('Open the DRIVE quick-menu tile'):
        camera.press('q', navigation=True)
        camera.select_q_tile(*Q_TILE)
        assert camera.q_assignment((Q_TILE[0] - 1) * 4 + Q_TILE[1] - 1) == DRIVE_ITEM
    with guide.step(f'Choose {label}'):
        _dial_to(camera, DRIVE_ITEM, choice)
    camera.press('menu')
    try:
        camera.wait_until(lambda: drive_state(camera) == (int(enabled), mode),
                          f'DRIVE {label}: FOCUS BKT {enabled}, stock DRIVE {mode}', seconds=15)
    except RuntimeError as error:
        raise AssertionError((label, drive_state(camera))) from error
    saved(camera, 'enabled', enabled, 'FM_focusBkt_enabled')
    camera.return_to_shooting()


DRIVE_MENU = 0x80        # stock's DRIVE screen
# Stock FUNCTION (Fn) SETTING: DOWN is Fn6 (row value 5); its FILM SIMULATION
# choice is value 9, which opens stock's film list, menu 137.
FUNCTION_SETTING = ref(menu='ui_qfn_fn_buttons_node')
FN_DOWN, FN_FILM_SIMULATION, FILM_SIMULATION_MENU = 5, 9, 137
DRIVE_ROWS = 10          # stock's nine DRIVE modes and FOCUS BKT
FOCUS_BKT_ROW = 7        # after DR BKT
# The settings of stock's DRIVE rows from STILL IMAGE to ADV. 2, in order.
STOCK_DRIVE_SETTINGS = (0x267, 0x2f5, 0x1d0, 0x224, 0x26d, 0x22b, 0x26f, 0x272, 0x26c)


def drive_row(camera, rows=DRIVE_ROWS):
    """The DRIVE screen's row under the cursor, by its setting, or None."""
    setting = camera.menu()['setting_id']
    if setting == focus_setting(camera):
        return FOCUS_BKT_ROW
    if setting not in STOCK_DRIVE_SETTINGS:
        return None
    row = STOCK_DRIVE_SETTINGS.index(setting)
    return row + 1 if rows == DRIVE_ROWS and row >= FOCUS_BKT_ROW else row


def open_drive_screen(camera, guide, rows=DRIVE_ROWS):
    """The DRIVE button (on the X-E2S the DRIVE/zoom-in button below PLAY, stock KEY_ISO; the trash button is AUTO/DEL) opens
    stock's DRIVE screen on the current mode."""
    camera.return_to_shooting()
    with guide.step('Press DRIVE'):
        camera.press('drive')
        camera.wait_until(lambda: camera.menu()['menu_id'] == DRIVE_MENU and drive_row(camera, rows) is not None,
                          'DRIVE screen open', seconds=15)
    return drive_row(camera, rows)


def shown(camera):
    """The picture on the LCD now, as bytes."""
    display = camera.session.sample(False)['display']
    instances = [display['selected_instance']] if display['selected_instance'] is not None else \
        [item['instance'] for item in display['instances']]
    for instance in instances:
        frame = camera.board.scanout(instance, png=False)
        if frame is not None and frame.rgb is not None:
            return frame.rgb.tobytes()
    return None


def move_to(camera, row, rows=DRIVE_ROWS):
    """UP or DOWN, the short way round, until the cursor is on `row` and the
    screen has redrawn for it."""
    current = drive_row(camera, rows)
    while current != row:
        key = 'down' if (row - current) % rows <= rows // 2 else 'up'
        before = shown(camera)
        camera.press(key)
        current = (current + (1 if key == 'down' else -1)) % rows
        camera.wait_until(lambda: drive_row(camera, rows) == current and shown(camera) not in (None, before),
                          f'DRIVE row {current}', seconds=15, track_frames=False)


def choose_on_screen(camera, guide, label, row, enabled, mode, png=None):
    """Choose `label` in stock's DRIVE screen with MENU/OK, and check FOCUS BKT
    and stock DRIVE."""
    open_drive_screen(camera, guide)
    with guide.step(f'Choose {label}'):
        move_to(camera, row)
        if png:
            (camera.output / f'{png}.png').write_bytes(camera.capture().png())
        camera.press('menu')
    try:
        camera.wait_until(lambda: drive_state(camera) == (int(enabled), mode),
                          f'DRIVE {label}: FOCUS BKT {enabled}, stock DRIVE {mode}', seconds=15)
    except RuntimeError as error:
        raise AssertionError(('DRIVE screen', label, drive_state(camera))) from error
    saved(camera, 'enabled', enabled, 'FM_focusBkt_enabled')
    camera.return_to_shooting()


def choose_focus_bkt(camera, guide):
    choose_on_screen(camera, guide, 'FOCUS BKT', FOCUS_BKT_ROW, True, STILL_IMAGE)


def shoot(camera, guide, title, frames, step):
    """One press: `frames` JPEGs, and the lens one STEP nearer infinity at
    each next frame; the photographer's focus mode is unchanged."""
    camera.return_to_shooting()
    settle_exposure(camera)
    focus = lambda: camera.word(camera.symbols['ui_input_settings'] + FOCUS_MODE)
    before = focus()
    start = lens_position(camera)
    with guide.step(title):
        photo = camera.take_photo(expected_count=frames, hold_seconds=0.2) if frames > 1 \
            else camera.take_photo()
    assert len(photo['photos']) == frames, photo['photos']
    end = lens_position(camera)
    guide.report.setdefault('focus_bkt_shots', []).append(dict(frames=frames, step=step, start=start, end=end))
    # Stock adds a fixed take-up to a move that reverses the lens's direction:
    # the series' first move after a nearer focus overshoots once.
    extra = start - end - (frames - 1) * step_units(step)
    guide.report.setdefault('focus_bkt_extra', []).append(extra)
    # In AF-S or AF-C the shot focuses first, so only manual focus keeps the lens.
    if before == 0:
        assert extra == 0 if frames == 1 else 0 <= extra <= TAKE_UP_MAX, (start, end, frames, step)
    camera.wait_until(lambda: focus() == before, 'focus mode restored', seconds=15)
    camera.wait_until(lambda: camera.word(camera.symbols['FM_focusBkt_taken']) == 0,
                      'FOCUS BKT sequence finished', seconds=15)
    camera.return_to_shooting()


# The walkthroughs reach SHOOT WITHOUT LENS through stock's menu tree.
STOCK_MENU = {'menu': {'style': 'stock'}}
stock_menu = card_files({SETTINGS: json.dumps(STOCK_MENU).encode('ascii')})


@stock_menu
@still_capture_inputs
@walkthrough('Choose FOCUS BKT with the DRIVE button')
def ready(camera, guide):
    camera.prepare_still_capture()
    manual_focus(camera, guide)  # FOCUS BKT steps the lens only in MF
    with guide.step('Hold Q to edit the quick menu'):
        camera.hold_until('q', lambda menu: menu['pointer'] == camera.address('edit_quick_menu'))
    tile = (Q_TILE[0] - 1) * 4 + Q_TILE[1] - 1
    with guide.step('Choose the tile you want to change', f'Row {Q_TILE[0]}, column {Q_TILE[1]}.'):
        camera.select_q_tile(*Q_TILE)
        assert camera.menu()['selected_item']['value'] == tile
    camera.press('menu')
    with guide.step('Choose DRIVE'):
        key = camera.assignment_key(DRIVE_ITEM)
        camera.until('up', lambda m: m['selected_item']['value'] == key, 60)
    camera.press('menu')
    assert camera.q_assignment(tile) == DRIVE_ITEM
    camera.return_to_shooting()
    with guide.step('The SHOOTING MENU has no FOCUS BKT SETTING in STILL IMAGE'):
        assert row_status(camera) == HIDDEN
    choose_focus_bkt(camera, guide)
    with guide.step('The DRIVE quick-menu tile shows FOCUS BKT as STILL IMAGE'):
        camera.press('q', navigation=True)
        camera.select_q_tile(*Q_TILE)
        assert camera.q_preview(DRIVE_ITEM) == STILL_IMAGE, camera.q_preview(DRIVE_ITEM)
    camera.return_to_shooting()
    assert drive_state(camera) == (1, STILL_IMAGE), drive_state(camera)


@stock_menu
@still_capture_inputs
@walkthrough('Open FOCUS BKT SETTING', start_from=ready)
def row(camera, guide):
    item = ref(menu='focus_bkt_setting_item')
    with guide.step(t'Choose {item.path()}'):
        assert row_status(camera) != HIDDEN
        shooting_menu(camera)
        camera.select_menu_item(item)
    camera.open_menu_item(item)
    with guide.step(t'{item}', 'Choose the frames, step and interval of the bracket.'):
        assert camera.menu()['setting_id'] == camera.setting_id(
            camera.inventory.items[camera.symbols['focus_bkt_setting_item']]), camera.menu()
    camera.return_to_shooting()


@stock_menu
@still_capture_inputs
@walkthrough('Choose DRIVE FOCUS BKT, STILL IMAGE and CONTINUOUS', start_from=ready)
def drive(camera, guide):
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)
    with guide.step('The SHOOTING MENU has no FOCUS BKT SETTING in STILL IMAGE'):
        assert row_status(camera) == HIDDEN
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)
    choose_on_screen(camera, guide, 'FOCUS BKT', FOCUS_BKT_ROW, True, STILL_IMAGE, 'focus-bkt-drive-screen')
    with guide.step(f'In MANUAL the shooting display asks: {PROMPTS[1]}'):
        prompted(camera, 1)
        (camera.output / 'focus-bkt-manual-nearest.png').write_bytes(camera.capture().png())
    press_to(camera, guide, 'menu', 'Focus on the nearest point and press MENU/OK', 3)
    with guide.step('MANUAL READY shows the frames there are up to infinity, and the STEP set'):
        room = lens_position(camera) - infinity(camera)
        frames = min(DEFAULTS['frames'], -(-room // step_units(DEFAULTS['step'])) + 1)
        assert plan(camera) == (frames, DEFAULTS['step']), (plan(camera), room)
        (camera.output / 'focus-bkt-manual-ready.png').write_bytes(camera.capture().png())
    with guide.step('BACK on READY keeps READY and FOCUS BKT'):
        camera.press('back')
        prompted(camera, 3)
        assert drive_state(camera) == (1, STILL_IMAGE), drive_state(camera)
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)
    choose_focus_bkt(camera, guide)
    choose_drive(camera, guide, 'CONTINUOUS', CONTINUOUS, False, CONTINUOUS)
    with guide.step('The SHOOTING MENU has no FOCUS BKT SETTING in CONTINUOUS'):
        assert row_status(camera) == HIDDEN
    choose_focus_bkt(camera, guide)
    choose(camera, guide, 'focus_bkt_frames_item', 1, '2', 'frames', 2, 'FM_focusBkt_frames')
    shoot(camera, guide, 'Shoot FOCUS BKT, 2 frames', 2, DEFAULTS['step'])
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)
    shoot(camera, guide, 'Shoot STILL IMAGE: one frame', 1, DEFAULTS['step'])


@stock_menu
@still_capture_inputs
@walkthrough('Every other BKT DRIVE choice turns FOCUS BKT off', start_from=ready)
def drive_brackets(camera, guide):
    for choice, (label, mode) in BKT_CHOICES.items():
        choose_focus_bkt(camera, guide)
        choose_drive(camera, guide, label, choice, False, mode)
    choose_drive(camera, guide, 'STILL IMAGE', STILL_IMAGE, False, STILL_IMAGE)


@stock_menu
@still_capture_inputs
@walkthrough('Every ADV. DRIVE choice turns FOCUS BKT off', start_from=ready)
def drive_adv(camera, guide):
    for choice, (label, mode) in ADV_CHOICES.items():
        choose_focus_bkt(camera, guide)
        choose_drive(camera, guide, label, choice, False, mode)
    choose_drive(camera, guide, 'STILL IMAGE', STILL_IMAGE, False, STILL_IMAGE)


@stock_menu
@still_capture_inputs
@walkthrough('BACK in stock\'s DRIVE screen keeps FOCUS BKT', start_from=ready)
def drive_back(camera, guide):
    choose_focus_bkt(camera, guide)
    assert open_drive_screen(camera, guide) == FOCUS_BKT_ROW
    with guide.step('Press BACK'):
        camera.press('back')
        camera.return_to_shooting()
    assert drive_state(camera) == (1, STILL_IMAGE), drive_state(camera)
    saved(camera, 'enabled', True, 'FM_focusBkt_enabled')
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)


def observe_calls(camera, name, log=None):
    """A list that grows by one at each call of routine `name`; with `log`,
    each call also appends (name, R0) to it."""
    calls, address = [], camera.symbols[name]

    def called(cpu):
        calls.append(1)
        if log is not None:
            log.append((name, int(cpu.reg_read(registers.R0))))
    for alias in (0, 0x40000000):
        camera._probes.setdefault(address + alias, [])
        camera.__dict__.setdefault('_observation_probes', ProbeTable()).setdefault(address + alias, []).append(called)
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    return calls


@contextlib.contextmanager
def calls_through_capture(camera, names):
    """The calls of `names` in order, as (name, R0), kept while a capture
    pauses the menu's probes."""
    log = []
    for name in names:
        observe_calls(camera, name, log)
    points = tuple(camera.symbols[name] + alias for name in names for alias in (0, 0x40000000))
    pause = camera.pause_menu_probes

    @contextlib.contextmanager
    def keeping(retain=(), **options):
        with pause(retain=tuple(retain) + points, **options):
            yield
    camera.pause_menu_probes = keeping
    try:
        yield log
    finally:
        camera.pause_menu_probes = pause


def power_off_held(camera, cancels, held):
    """Whether lib/power-hold cancels AUTO POWER OFF (stock timer 3) each
    second: three cancels within 5 s, or none."""
    before = len(cancels)
    try:
        camera.wait_until(lambda: len(cancels) >= before + 3, 'three held seconds', seconds=5)
    except (AssertionError, RuntimeError):
        assert not held, 'AUTO POWER OFF is not held'
    else:
        assert held, 'AUTO POWER OFF is held'


def series_plan(camera):
    """The running series' plan, or the last one's: first position, last position, frames (move.h)."""
    at = camera.symbols['FM_focusBkt_plan']
    return tuple(int.from_bytes(bytes(camera.board.read_memory(at + offset, 4, 0)), 'little', signed=True)
                 for offset in (0, 4, 8))


def three_frames(camera, guide, interval=0):
    """MANUAL, FRAMES 3, STEP 1: the emulated lens has travel left for all three frames."""
    choose(camera, guide, 'focus_bkt_mode_item', MANUAL, 'MANUAL', 'mode', MANUAL, 'FM_focusBkt_mode')
    choose(camera, guide, 'focus_bkt_frames_item', 2, '3', 'frames', 3, 'FM_focusBkt_frames')
    choose(camera, guide, 'focus_bkt_step_item', 0, '1', 'step', 1, 'FM_focusBkt_step')
    if interval:
        choose(camera, guide, 'focus_bkt_interval_item', interval, f'{interval}s', 'interval', interval,
               'FM_focusBkt_interval')
    camera.return_to_shooting()


@contextlib.contextmanager
def one_press(camera, guide, title, photos, calls=()):
    """One full press for a series that take_photo does not follow: it waits 15 s for a picture. Yields the calls of
    `calls` as they come and `run(done, name, seconds)`, which lets the camera go on until `done()`. At the end the SD
    card has `photos` more photos."""
    from tools.walkthroughs.photos import PhotoInventory
    board, contacts = camera.board, camera._contacts()
    limit = lambda: board.virtual_ticks + 3 * TICKS

    def run(done, name, seconds):
        camera.wait_until(done, name, seconds=seconds, track_frames=False, max_run_instructions=300_000,
                          ignored_devices=(board.native_storage_nodes['sd-host'],))

    def pause(seconds):
        until = board.virtual_ticks + int(seconds * TICKS)
        run(lambda: board.virtual_ticks >= until, f'{seconds} s', seconds + 1)
    run.pause = pause
    settle_exposure(camera)
    inventory = PhotoInventory(board, camera.photo_store)
    before = set(inventory.poll(strict=True))
    with calls_through_capture(camera, calls) as log, guide.step(title), camera._input(), camera.pause_menu_probes():
        contacts.stage('shutter_button', 'half_press', deadline=limit())
        pause(0.6)
        contacts.stage('shutter_button', 'full_press', deadline=limit())
        pause(0.2)
        contacts.release('shutter_button', deadline=limit())
        yield log, run
        pause(1)
        taken = sorted(set(inventory.poll(strict=True)) - before)
    assert len(taken) == photos, taken


@stock_menu
@still_capture_inputs
@walkthrough('FOCUS BKT setup keeps stock AUTO POWER OFF, and MENU/OK postpones it', start_from=ready)
def power_off(camera, guide):
    """While FOCUS BKT is only chosen, AUTO POWER OFF runs as in stock. The
    guide takes MENU/OK in stock's packet read, and stock still dispatches an
    empty event for it, which restarts AUTO POWER OFF
    (ui_restart_timer3_from_settings) as any stock key does (lib/menu/activity)."""
    word = lambda name: camera.word(camera.symbols[name])
    choose_focus_bkt(camera, guide)
    cancels = observe_calls(camera, 'ui_cancel_timer3')
    restarts = observe_calls(camera, 'ui_restart_timer3_from_settings')
    with guide.step('FOCUS NEAREST leaves AUTO POWER OFF to stock'):
        assert word('FM_focusBkt_guide') == 1
        power_off_held(camera, cancels, False)
    with guide.step('MENU/OK on FOCUS NEAREST sets START and postpones AUTO POWER OFF'):
        before = len(restarts)
        camera.press('menu')
        camera.wait_until(lambda: word('FM_focusBkt_guide') == 3, 'READY', seconds=15)
        assert len(restarts) > before, (before, len(restarts))
        power_off_held(camera, cancels, False)
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)


@stock_menu
@still_capture_inputs
@walkthrough('Turning the focus ring on the FOCUS BKT guide postpones AUTO POWER OFF', start_from=ready)
def ring_power_off(camera, guide):
    """Stock posts nothing to its UI while the focus ring turns
    (record_apply_saved_work_triplet); lib/focus hears the new MF distance and
    FOCUS BKT restarts AUTO POWER OFF through lib/power-hold while its guide
    asks for a point. Fails until the emulator models a lens and its ring."""
    word = lambda name: camera.word(camera.symbols[name])
    choose_focus_bkt(camera, guide)
    restarts = observe_calls(camera, 'ui_restart_timer3_from_settings')
    with guide.step('Turning the focus ring on FOCUS NEAREST postpones AUTO POWER OFF'):
        assert word('FM_focusBkt_guide') == 1
        before, position = len(restarts), lens_position(camera)
        camera.turn_control('focus_ring', 1, lambda: lens_position(camera) != position, seconds=5)
        camera.wait_until(lambda: len(restarts) > before, 'AUTO POWER OFF restarted', seconds=5)
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)


@stock_menu
@still_capture_inputs
@walkthrough('A FOCUS BKT series holds off AUTO POWER OFF until it ends', start_from=ready)
def power_hold(camera, guide):
    """lib/power-hold takes AUTO POWER OFF from the first frame's exposure
    and gives it back to stock (ui_restart_timer3_from_settings) when the
    series ends, after its third frame."""
    word = lambda name: camera.word(camera.symbols[name])
    three_frames(camera, guide)
    settle_exposure(camera)
    names = ('FM_PictureSaved_emit', 'FM_PowerHold_take', 'FM_PowerHold_give', 'ui_restart_timer3_from_settings')
    with calls_through_capture(camera, names) as calls:
        with guide.step('Shoot a series: its first frame holds AUTO POWER OFF, its end gives it back'):
            camera.take_photo(expected_count=3, hold_seconds=0.2)
            camera.wait_until(lambda: not word('FM_focusBkt_taken') and
                              any(name == 'FM_PowerHold_give' for name, _ in calls), 'hold given back', seconds=30)
    order = [name for name, _ in calls if name != 'ui_restart_timer3_from_settings']
    guide.report['focus_bkt_power_hold'] = [name for name, _ in calls]
    # Taken once as the first frame is exposed, held through the others, given back once after the last.
    assert order == ['FM_PowerHold_take', *['FM_PictureSaved_emit'] * 3, 'FM_PowerHold_give'], calls
    give = [name for name, _ in calls].index('FM_PowerHold_give')
    assert 'ui_restart_timer3_from_settings' in [name for name, _ in calls][give:], calls
    assert word('FM_focusBkt_stop') == COMPLETE, word('FM_focusBkt_stop')


@stock_menu
@still_capture_inputs
@walkthrough('A saved file with no exposure starts no FOCUS BKT series', start_from=ready)
def saved_without_exposure(camera, guide):
    """On the X-E2S (kit 168, 2026-12-22) a JPEG written to the photo folder over USB, with FOCUS BKT MANUAL at its
    prompt and 5 FRAMES, was counted as the series' first frame: the camera took the other four by itself.
    lib/capture-sequence no longer takes such a file for a picture (exr2/tests); here it is told of a saved picture
    with none exposed, which must start nothing. The emulator cannot create a file through stock's storage request (it
    stops in the FAT cache), so the file itself is not written here."""
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.photos import PhotoInventory
    word = lambda name: camera.word(camera.symbols[name])
    board = camera.board
    choose(camera, guide, 'focus_bkt_mode_item', MANUAL, 'MANUAL', 'mode', MANUAL, 'FM_focusBkt_mode')
    choose(camera, guide, 'focus_bkt_frames_item', 4, '5', 'frames', 5, 'FM_focusBkt_frames')
    camera.return_to_shooting()
    settle_exposure(camera)
    photos = PhotoInventory(board, camera.photo_store)
    before = photos.poll(strict=True)
    state = lambda: (word('FM_focusBkt_guide'), word('FM_focusBkt_taken'))
    try:
        camera.wait_until(lambda: state()[0] and not state()[1], 'FOCUS BKT waits for the shutter', seconds=10)
    except Exception as error:
        raise AssertionError(f'FOCUS BKT does not wait for the shutter: guide, taken {state()}') from error
    waiting = state()
    with calls_through_capture(camera, ('FM_CaptureSequenceProvider_press',)) as presses:
        with guide.step('A file saved with no exposure: FOCUS BKT still waits for the shutter and takes no picture'):
            guest_call(board, camera.symbols['FM_CaptureSequence_saved'])
            target = board.virtual_ticks + 12 * 12_000_000   # four more frames would take less
            camera.wait_until(lambda: board.virtual_ticks >= target, 'a series, were one started, shoots its frames',
                              seconds=13, until_tick=target, track_frames=False)
    after = photos.poll(strict=False)
    guide.report['focus_bkt_saved_without_exposure'] = dict(presses=len(presses), new=sorted(set(after) - set(before)))
    assert not presses, f'FOCUS BKT pressed the shutter: {presses}'
    assert set(after) == set(before), f'pictures nobody took: {sorted(set(after) - set(before))}'
    assert state() == waiting, f'a series started with no exposure: guide, taken {state()}, were {waiting}'


def wait_in_interval(camera, guide):
    three_frames(camera, guide, interval=10)
    wait_after_first_frame(camera, guide)


def wait_after_first_frame(camera, guide):
    """Three FRAMES, INTERVAL 10s: the first is saved, the lens has moved on and the series waits for the second."""
    word = lambda name: camera.word(camera.symbols[name])
    settle_exposure(camera)
    with guide.step('Shoot a series with INTERVAL 10s: it waits after the first frame'):
        camera.take_photo(hold_seconds=0.2)
        camera.wait_until(lambda: word('FM_focusBkt_taken') == 1 and lens_position(camera) != series_plan(camera)[0],
                          'the series waits for its second frame', seconds=5)


def ended_at_once(camera, presses):
    """The series ended when the photographer turned away, not 10 s after the frame."""
    word = lambda name: camera.word(camera.symbols[name])
    camera.wait_until(lambda: not word('FM_focusBkt_taken'), 'the series ended', seconds=3)
    assert word('FM_focusBkt_stop') == ABANDONED, word('FM_focusBkt_stop')
    assert not presses, f'FOCUS BKT pressed the shutter: {presses}'


@stock_menu
@still_capture_inputs
@walkthrough('Playback ends a FOCUS BKT series that waits for its INTERVAL', start_from=ready)
def playback_in_interval(camera, guide):
    wait_in_interval(camera, guide)
    with calls_through_capture(camera, ('FM_CaptureSequenceProvider_press',)) as presses:
        with guide.step('Press PLAY: the series ends'):
            camera.press('play', navigation=True, capture=False)
            ended_at_once(camera, presses)
        with guide.step('Press PLAY again: back in shooting, no frame follows'):
            camera.press('play', navigation=True, capture=False)
            camera.return_to_shooting()
            target = camera.board.virtual_ticks + 12 * 12_000_000   # past the INTERVAL
            camera.wait_until(lambda: camera.board.virtual_ticks >= target, 'the INTERVAL passes', seconds=13,
                              until_tick=target, track_frames=False)
            assert not presses and not camera.word(camera.symbols['FM_focusBkt_taken']), presses


@stock_menu
@still_capture_inputs
@walkthrough('Switching the camera off ends a FOCUS BKT series that waits for its INTERVAL', start_from=ready)
def power_off_in_interval(camera, guide):
    """The camera sleeps with its RAM kept and its timers stopped, so a series still waiting then went on after
    the next power on. The emulator does not model the wake: the series must have ended before the sleep."""
    wait_in_interval(camera, guide)
    with calls_through_capture(camera, ('FM_CaptureSequenceProvider_press',)) as presses:
        with guide.step('Turn POWER off: the series ends'):
            camera.set_input('power_switch', 'position', position='OFF', edge=True)
            ended_at_once(camera, presses)


@stock_menu
@still_capture_inputs
@walkthrough('MENU/OK ends a FOCUS BKT series that waits for its INTERVAL', start_from=ready)
def menu_in_interval(camera, guide):
    """The series once waited under the menu and went on by itself after it."""
    wait_in_interval(camera, guide)
    with calls_through_capture(camera, ('FM_CaptureSequenceProvider_press',)) as presses:
        with guide.step('Press MENU/OK: the menu opens and the series ends'):
            camera.press('menu')
            assert camera.menu_is_open()
            ended_at_once(camera, presses)
        with guide.step('Back in shooting, no frame follows'):
            camera.return_to_shooting()
            target = camera.board.virtual_ticks + 12 * TICKS    # past the INTERVAL
            camera.wait_until(lambda: camera.board.virtual_ticks >= target, 'the INTERVAL passes', seconds=13,
                              until_tick=target, track_frames=False)
            assert not presses and not camera.word(camera.symbols['FM_focusBkt_taken']), presses
    prompted(camera, 1)


# Not from `ready`: a guide that resumes another keeps that one's inputs, which have no microphone.
@card_files({SETTINGS: json.dumps({**STOCK_MENU, 'focus_bkt': {'enabled': True, 'frames': 3, 'step': 1,
                                                               'interval': 10}}).encode('ascii')})
@movie_recording_inputs
@walkthrough('A movie ends a FOCUS BKT series that waits for its INTERVAL')
def movie_in_interval(camera, guide):
    """The movie button works in STILL IMAGE too. The series once waited while the movie was recorded and went on by
    itself after it."""
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    camera.return_to_shooting()
    wait_after_first_frame(camera, guide)
    movie = saved_movie(camera, card_movie_paths(camera), 1)
    encoded = avc_state(camera)['frames']
    with calls_through_capture(camera, ('FM_CaptureSequenceProvider_press',)) as presses:
        with guide.step('Press the movie button: a movie is recorded and the series ends'):
            press_movie_button(camera, guide, lambda: avc_state(camera)['frames'] > encoded, 'the movie is recorded', 15,
                               capture=False, start=True)
            ended_at_once(camera, presses)
        with guide.step('Press it again: the movie is saved and no frame follows'):
            press_movie_button(camera, guide, movie, 'the movie is saved', 45, capture=False, start=False)
            camera.return_to_shooting()
            assert not presses and not camera.word(camera.symbols['FM_focusBkt_taken']), presses
    prompted(camera, 1)


SHUTTER_SPEED = 0xb0    # ui_input_settings: 13 is 30 s, one more each third of a stop


@stock_menu
@still_capture_inputs
@walkthrough('A FOCUS BKT series waits for its 30 s exposures', start_from=ready)
def long_exposure(camera, guide):
    """The series once gave a pressed frame about 20 s. At 30 s it ended while its second frame was exposing, then took
    that frame for the first of a new series, and so on to infinity: six pictures and more for FRAMES 3."""
    word = lambda name: camera.word(camera.symbols[name])
    speed = lambda: camera.word(camera.symbols['ui_input_settings'] + SHUTTER_SPEED)
    three_frames(camera, guide)
    choose(camera, guide, 'focus_bkt_frames_item', 1, '2', 'frames', 2, 'FM_focusBkt_frames')
    camera.set_control_position('shutter_speed_dial', 'T', lambda: 13 <= speed() <= 75)
    camera.return_to_shooting()
    with guide.step('Set a shutter speed of 30 s'):
        while speed() != 13:
            camera.dial(-1)
    with one_press(camera, guide, 'Shoot a series: it waits for each exposure and ends after its second frame', 2,
                   ('FM_CaptureSequenceProvider_press',)) as (presses, run):
        run(lambda: word('FM_focusBkt_stop'), 'the series ended', 90)
        run.pause(10)       # another series would press again 1 s after the last picture
    assert word('FM_focusBkt_stop') == COMPLETE and not word('FM_focusBkt_taken'), word('FM_focusBkt_stop')
    assert len(presses) == 1, presses
    first, last, frames = series_plan(camera)
    assert frames == 2 and first - last == step_units(1), (first, last, frames)
    prompted(camera, 1)


# Not from `ready`: a guide that resumes another keeps that one's SD card.
@card_files({SETTINGS: json.dumps({**STOCK_MENU,
                                   'focus_bkt': {'enabled': True, 'frames': 3, 'step': 1}}).encode('ascii')})
@sd_card_transfer(20_000)       # so slow that a picture's file takes seconds
@still_capture_inputs
@walkthrough('The focus switch moved before a frame is saved ends a FOCUS BKT series')
def focus_switched(camera, guide):
    """Between a frame's exposure and its file the focus switch once left FRAMES LEFT on the display for good, and the
    guide away."""
    word = lambda name: camera.word(camera.symbols[name])
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    camera.return_to_shooting()
    position = camera.catalog.data['inputs']['focus_positions']['afs']
    with one_press(camera, guide, 'Shoot a series and move the focus switch to S before the frame is saved', 1,
                   ('FM_PictureExposed_emit', 'FM_PictureSaved_emit')) as (calls, run):
        run(lambda: calls, 'the frame is exposing', 5)
        run.pause(0.5)      # and now exposed
        camera._contacts().position('focus_mode_selector', position, deadline=camera.board.virtual_ticks + 3 * TICKS)
        assert [name for name, _ in calls] == ['FM_PictureExposed_emit'], calls
        run(lambda: word('FM_focusBkt_stop'), 'the series ended', 20)
        run.pause(3)
    assert word('FM_focusBkt_stop') == INTERRUPTED and not word('FM_focusBkt_taken'), word('FM_focusBkt_stop')
    camera.return_to_shooting()
    camera.wait_until(lambda: prompt(camera) == WARNING, f'{WARNING} drawn', seconds=15)
    with guide.step(f'Set the focus switch to M: the shooting display asks {PROMPTS[1]}'):
        camera.set_focus_mode('mf')
        camera.return_to_shooting()
        prompted(camera, 1)


@stock_menu
@still_capture_inputs
@walkthrough('A FOCUS BKT series runs with IMAGE DISP. on', start_from=ready)
def image_review(camera, guide):
    """With IMAGE DISP. on, the X-E2S numbers a picture's file before it tells the UI that the exposure is over
    (0x83d), which FOCUS BKT once waited for: no series started."""
    word = lambda name: camera.word(camera.symbols[name])
    three_frames(camera, guide)
    leave_guide(camera)
    screen = ref(menu='ui_setup_menu_node', key=0x79)
    item = ref(menu=0x58, key=0, via=screen)
    with guide.step('Choose IMAGE DISP. 1.5 SEC'):
        camera.select_menu_item(item)
        camera.open_menu_item(item)
        select_value(camera, 3)
        camera.press('menu')
    camera.return_to_shooting()
    with one_press(camera, guide, 'Shoot a series: each frame is shown, then the next is taken', 3) as (_, run):
        run(lambda: word('FM_focusBkt_stop'), 'the series ended', 30)
        run.pause(3)
    assert word('FM_focusBkt_stop') == COMPLETE and not word('FM_focusBkt_taken'), word('FM_focusBkt_stop')
    prompted(camera, 1)


# Where stock shows a BKT DRIVE icon in live view (LCD pixels x0, y0, x1, y1).
DRIVE_ICON = (0, 270, 45, 315)


def drive_icon_ink(camera):
    """White icon pixels where stock shows a BKT DRIVE icon."""
    camera.return_to_shooting()
    x0, y0, x1, y1 = DRIVE_ICON
    pixels = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('L'))[y0:y1, x0:x1]
    return int((pixels > 235).sum())


@stock_menu
@still_capture_inputs
@walkthrough('Live view shows FOCUS BKT where stock shows a BKT DRIVE', start_from=ready)
def drive_live_view(camera, guide):
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)
    with guide.step('Live view with STILL IMAGE'):
        still = drive_icon_ink(camera)
    choose_drive(camera, guide, 'DYNAMIC RANGE BKT', 6, False, 6)
    with guide.step('Live view with DR BKT'):
        stock = drive_icon_ink(camera)
    choose_focus_bkt(camera, guide)
    with guide.step('Live view with FOCUS BKT'):
        focus = drive_icon_ink(camera)
    assert still < stock // 4 and stock // 2 < focus < stock * 2, (still, stock, focus)
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)


@stock_menu
@still_capture_inputs
@walkthrough('Choose FOCUS BKT FRAMES', start_from=ready)
def frames(camera, guide):
    for count in FRAME_CHOICES:
        choose(camera, guide, 'focus_bkt_frames_item', count - 1, str(count), 'frames', count, 'FM_focusBkt_frames')
        if count <= 3:
            shoot(camera, guide, f'Shoot FOCUS BKT, {count} frames', count, DEFAULTS['step'])


@stock_menu
@still_capture_inputs
@walkthrough('Choose each FOCUS BKT STEP', start_from=ready)
def steps(camera, guide):
    choose(camera, guide, 'focus_bkt_frames_item', 1, '2', 'frames', 2, 'FM_focusBkt_frames')
    for step in range(1, 11):
        choose(camera, guide, 'focus_bkt_step_item', step - 1, str(step), 'step', step, 'FM_focusBkt_step')
        if step in (1, 10):
            shoot(camera, guide, f'Shoot FOCUS BKT at STEP {step}', 2, step)


@stock_menu
@still_capture_inputs
@walkthrough('Choose each FOCUS BKT INTERVAL', start_from=ready)
def intervals(camera, guide):
    choose(camera, guide, 'focus_bkt_frames_item', 1, '2', 'frames', 2, 'FM_focusBkt_frames')
    for seconds in range(11):
        choose(camera, guide, 'focus_bkt_interval_item', seconds, f'{seconds}s', 'interval', seconds,
               'FM_focusBkt_interval')


@stock_menu
@still_capture_inputs
@walkthrough('Shoot FOCUS BKT with and without an INTERVAL', start_from=ready)
def interval_shots(camera, guide):
    choose(camera, guide, 'focus_bkt_frames_item', 1, '2', 'frames', 2, 'FM_focusBkt_frames')
    for seconds in (0, 2):
        choose(camera, guide, 'focus_bkt_interval_item', seconds, f'{seconds}s', 'interval', seconds,
               'FM_focusBkt_interval')
        shoot(camera, guide, f'Shoot FOCUS BKT, INTERVAL {seconds}s', 2, DEFAULTS['step'])


@stock_menu
@still_capture_inputs
@walkthrough('A FOCUS BKT series shows the frames it has left', start_from=ready)
def frames_left(camera, guide):
    """READY shows FRAMES LEFT 3 for FRAMES 3. When the shutter fires
    (FM_PictureExposed, as a frame's exposure begins), before that frame is
    saved, it drops by one. The series end clears it without showing 0 for
    the guide's first screen."""
    word = lambda name: camera.word(camera.symbols[name])
    three_frames(camera, guide)
    settle_exposure(camera)
    with guide.step('MENU/OK sets START; READY shows FRAMES LEFT 3'):
        camera.press('menu')
        camera.wait_until(lambda: word('FM_focusBkt_guide') == 3 and plan_text(camera).startswith('FRAMES LEFT 3  '),
                          'READY with FRAMES LEFT 3', seconds=15)
        (camera.output / 'focus-bkt-frames-left.png').write_bytes(camera.capture().png())
    names = ('FM_PictureExposed_emit', 'FocusBkt_showLeft', 'FM_PictureSaved_emit')
    with calls_through_capture(camera, names) as calls:
        with guide.step('The shutter fires: FRAMES LEFT drops with each frame, before it is saved; the series end '
                        'clears it'):
            camera.take_photo(expected_count=3, hold_seconds=0.2)
            camera.wait_until(lambda: not word('FM_focusBkt_taken') and calls[-1:] == [('FocusBkt_showLeft', 0)],
                              'series ended', seconds=30)
            camera.wait_until(lambda: prompt(camera) == PROMPTS[1], f'FRAMES LEFT cleared, {PROMPTS[1]} again',
                              seconds=5)
    seen = [(name, value) if name == 'FocusBkt_showLeft' else name for name, value in calls]
    guide.report['focus_bkt_frames_left'] = seen
    left = lambda frames: ('FocusBkt_showLeft', frames)
    # Frame 1 starts the series; the series hears of its later frames itself.
    assert seen == ['FM_PictureExposed_emit', left(2), 'FM_PictureSaved_emit',
                    left(1), 'FM_PictureExposed_emit', 'FM_PictureSaved_emit',
                    left(0), 'FM_PictureExposed_emit', 'FM_PictureSaved_emit', left(0)], seen
    assert word('FM_focusBkt_stop') == COMPLETE, word('FM_focusBkt_stop')


@stock_menu
@still_capture_inputs
@walkthrough('FOCUS BKT takes one frame in AF-S, and AUTO shows no prompt there')
def af_s(camera, guide):
    """FOCUS BKT needs manual focus: with the focus switch on S the shooting
    display shows SET FOCUS MODE TO M, a press is one frame in MANUAL, and
    AUTO shows no screen and starts no series. The warning goes with FOCUS
    BKT. Back on M, AUTO's first screen returns."""
    ready(camera, guide)
    word = lambda name: camera.word(camera.symbols[name])
    focus = lambda: camera.word(camera.symbols['ui_input_settings'] + FOCUS_MODE)
    with guide.step('Set the focus switch to S'):
        camera.set_focus_mode('afs')
        assert focus() != 0
    camera.return_to_shooting()
    with guide.step(f'AF-S: the shooting display shows {WARNING}'):
        camera.wait_until(lambda: prompt(camera) == WARNING, 'warning drawn', seconds=15)
        (camera.output / 'focus-bkt-focus-mode.png').write_bytes(camera.capture().png())
    shoot(camera, guide, 'Shoot one frame in AF-S', 1, DEFAULTS['step'])
    assert not any(series_plan(camera)), series_plan(camera)
    choose(camera, guide, 'focus_bkt_mode_item', AUTO, 'AUTO', 'mode', AUTO, 'FM_focusBkt_mode')
    camera.return_to_shooting()
    settle_exposure(camera)
    with guide.step(f'AF-S with AUTO: {WARNING}, no AUTO screen'):
        camera.wait_until(lambda: word('FM_focusBkt_guide') == 1, 'AUTO first step', seconds=15)
        camera.wait_until(lambda: prompt(camera) == WARNING and plan(camera) is None, 'warning drawn', seconds=15)
    shoot(camera, guide, 'Shoot one frame in AF-S with AUTO', 1, DEFAULTS['step'])
    assert not word('FM_focusBkt_startSet') and prompt(camera) == WARNING, (word('FM_focusBkt_startSet'), prompt(camera))
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)
    with guide.step('STILL IMAGE: the warning is gone'):
        camera.return_to_shooting()
        camera.wait_until(lambda: prompt(camera) == '', 'warning gone', seconds=15)
    choose_focus_bkt(camera, guide)
    camera.return_to_shooting()
    camera.wait_until(lambda: prompt(camera) == WARNING, 'warning drawn', seconds=15)
    with guide.step('Set the focus switch to M'):
        camera.set_focus_mode('mf')
        assert focus() == 0
    camera.return_to_shooting()
    with guide.step(f'M: the shooting display asks: {PROMPTS[1]}'):
        prompted(camera, 1)


def page_statuses(camera):
    """Status of each FOCUS BKT SETTING row, by its item symbol."""
    item = ref(menu='focus_bkt_setting_item')
    shooting_menu(camera)
    camera.select_menu_item(item)
    camera.open_menu_item(item)
    menu = camera.menu()
    by_key = row_statuses(menu)
    camera.return_to_shooting()
    rows = ('focus_bkt_mode_item', 'focus_bkt_frames_item', 'focus_bkt_step_item', 'focus_bkt_interval_item')
    return {name: by_key.get(camera.inventory.items[camera.symbols[name]]['key'], HIDDEN) for name in rows}


def check_rows(camera, guide, mode):
    with guide.step('AUTO hides FRAMES and STEP' if mode == AUTO else 'MANUAL shows FRAMES and STEP'):
        statuses = page_statuses(camera)
        shown = {name for name, status in statuses.items() if status != HIDDEN}
        manual = {'focus_bkt_frames_item', 'focus_bkt_step_item'}
        expected = {'focus_bkt_mode_item', 'focus_bkt_interval_item'} | (set() if mode == AUTO else manual)
        assert shown == expected, statuses


PROMPTS = {1: 'FOCUS NEAREST, PRESS MENU/OK', 2: 'FOCUS FARTHEST, PRESS MENU/OK', 3: 'READY, PRESS SHUTTER'}  # prompt.c
WARNING = 'SET FOCUS MODE TO M'  # prompt.c


def prompt(camera):
    """The prompt the shooting display last drew (prompt.c)."""
    return bytes(camera.board.read_memory(camera.symbols['FocusBkt_prompt'], 32, 0)).split(b'\0', 1)[0].decode()


def plan_text(camera):
    """The FRAMES and STEP line the shooting display last drew (prompt.c)."""
    return bytes(camera.board.read_memory(camera.symbols['FocusBkt_plan_text'], 32, 0)).split(b'\0', 1)[0].decode()


def plan(camera):
    """FRAMES (FRAMES LEFT on READY) and STEP drawn on FOCUS FARTHEST and
    READY (prompt.c), or None."""
    match = re.fullmatch(r'FRAMES (?:LEFT )?(\d+)  STEP (\d+)', plan_text(camera))
    return (int(match[1]), int(match[2])) if match else None


def prompted(camera, step):
    """The screen's title is drawn; FOCUS FARTHEST's and READY's with FRAMES and STEP."""
    word = lambda name: camera.word(camera.symbols[name])
    camera.wait_until(lambda: word('FM_focusBkt_guide') == step and prompt(camera) == PROMPTS[step]
                      and (step == 1 or plan(camera)), f'"{PROMPTS[step]}" drawn', seconds=15)
    if step == 1:
        assert plan(camera) is None, plan(camera)


def press_to(camera, guide, key, title, step):
    """`key` on an AUTO screen moves to screen `step`; the title is drawn only
    in REC with no menu open."""
    with guide.step(title):
        camera.press(key)
    prompted(camera, step)


def set_points(camera, guide, png=None):
    """MENU/OK sets START, then END; READY follows. `png` names the
    screenshots of the three screens."""
    if png:
        (camera.output / f'{png}-nearest.png').write_bytes(camera.capture().png())
    press_to(camera, guide, 'menu', 'Focus on the nearest point and press MENU/OK', 2)
    far = plan(camera)
    if png:
        (camera.output / f'{png}-farthest.png').write_bytes(camera.capture().png())
    press_to(camera, guide, 'menu', 'Focus on the farthest point and press MENU/OK', 3)
    # FOCUS FARTHEST showed the series ending at the lens's position, which MENU/OK set as END.
    assert plan(camera) == far, (far, plan(camera))
    if png:
        (camera.output / f'{png}-ready.png').write_bytes(camera.capture().png())


def shot_as_planned(camera, planned):
    """The series takes the FRAMES READY showed."""
    assert series_plan(camera)[2] == planned[0], (planned, series_plan(camera))


@stock_menu
@still_capture_inputs
@walkthrough('Set FOCUS BKT AUTO with MENU/OK and shoot from READY', start_from=ready)
def auto(camera, guide):
    """MODE AUTO and MANUAL are each chosen and saved. In AUTO the shooting
    display asks for the nearest point (START), then the farthest (END), each
    set with MENU/OK at the lens's position, then shows READY with FRAMES and
    STEP; BACK keeps the screen and FOCUS BKT. A shot before
    READY is one frame. From READY one press shoots END to START, spaced by
    the depth of field: stock's for the lens and zoom at the displayed
    aperture, or 32 units per F-number when the lens gives the body none. The
    emulator has no focus ring, so both points are one position and the series is
    the END frame alone."""
    word = lambda name: camera.word(camera.symbols[name])
    signed = lambda value: value - (1 << 32) if value & (1 << 31) else value
    focus = lambda: camera.word(camera.symbols['ui_input_settings'] + FOCUS_MODE)
    choose(camera, guide, 'focus_bkt_mode_item', AUTO, 'AUTO', 'mode', AUTO, 'FM_focusBkt_mode')
    check_rows(camera, guide, AUTO)
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)
    with guide.step('STILL IMAGE shows no prompt'):
        camera.wait_until(lambda: word('FM_focusBkt_guide') == 0, 'prompt gone', seconds=15)
    choose_focus_bkt(camera, guide)
    with guide.step(f'DRIVE FOCUS BKT in AUTO asks: {PROMPTS[1]}'):
        prompted(camera, 1)
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)
    choose_on_screen(camera, guide, 'FOCUS BKT', FOCUS_BKT_ROW, True, STILL_IMAGE)
    with guide.step(f'FOCUS BKT from the DRIVE screen in AUTO asks: {PROMPTS[1]}'):
        prompted(camera, 1)
        (camera.output / 'focus-bkt-auto-drive-screen.png').write_bytes(camera.capture().png())
    report = guide.report.setdefault('focus_bkt_auto', [])
    camera.return_to_shooting()
    settle_exposure(camera)
    with guide.step('A shot before READY is one frame'):
        camera.take_photo()
    prompted(camera, 1)
    assert not word('FM_focusBkt_startSet') and not word('FM_focusBkt_taken')
    set_points(camera, guide, 'focus-bkt')
    with guide.step(f'{PROMPTS[3]}: BACK keeps {PROMPTS[3]}'):
        camera.press('back')
    prompted(camera, 3)
    assert word('FM_focusBkt_startSet') == 1 and word('FM_focusBkt_endSet') == 1
    planned = plan(camera)
    start = signed(word('FM_focusBkt_start'))
    with guide.step('Shoot the series from READY'):
        camera.take_photo()
        shot_as_planned(camera, planned)
    camera.wait_until(lambda: word('FM_focusBkt_stop') and not word('FM_focusBkt_taken'),
                      'FOCUS BKT sequence finished', seconds=15)
    prompted(camera, 1)
    first, last, frames = series_plan(camera)
    report.append(dict(mode='mf', first=first, last=last, frames=frames, start=start, stop=word('FM_focusBkt_stop')))
    # The series is END to START, both included: here one place, so one frame.
    assert (first, last, frames) == (lens_position(camera), start, 1), (first, last, frames, start)
    assert word('FM_focusBkt_stop') == COMPLETE, word('FM_focusBkt_stop')
    assert not word('FM_focusBkt_startSet') and not word('FM_focusBkt_endSet')
    assert focus() == 0
    with guide.step(f'BACK on {PROMPTS[1]} keeps {PROMPTS[1]} and FOCUS BKT'):
        camera.press('back')
        prompted(camera, 1)
        assert drive_state(camera) == (1, STILL_IMAGE), drive_state(camera)
    choose(camera, guide, 'focus_bkt_mode_item', MANUAL, 'MANUAL', 'mode', MANUAL, 'FM_focusBkt_mode')
    check_rows(camera, guide, MANUAL)


FOCALIZED_UI_KEY = 110  # focalized-ui mod.json feature key


@card_files({SETTINGS: json.dumps({**STOCK_MENU, 'mods': {'hidden': [FOCALIZED_UI_KEY]},
                                   'focus_bkt': {'enabled': True, 'mode': AUTO}}).encode('ascii')})
@still_capture_inputs
@walkthrough('FOCUS BKT AUTO prompts with FOCALIZED UI hidden')
def auto_stock_ui(camera, guide):
    """Chris's X-E2S hides FOCALIZED UI: the screens still show over the
    stock shooting display, and READY's press shoots the series."""
    three_screens(camera, guide, 'focus-bkt-focalized-hidden')


def three_screens(camera, guide, png):
    """AUTO's three screens through native keys, then the series."""
    word = lambda name: camera.word(camera.symbols[name])
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    camera.return_to_shooting()
    settle_exposure(camera)
    with guide.step(f'The shooting display asks: {PROMPTS[1]}'):
        prompted(camera, 1)
    set_points(camera, guide, png)
    with guide.step(f'MENU/OK on {PROMPTS[3]} opens the menu; BACK there keeps {PROMPTS[3]}'):
        camera.shooting_menu()
        camera.return_to_shooting()
    prompted(camera, 3)
    planned = plan(camera)
    with guide.step('Shoot the series from READY'):
        camera.take_photo()
        shot_as_planned(camera, planned)
    camera.wait_until(lambda: word('FM_focusBkt_stop') and not word('FM_focusBkt_taken'),
                      'FOCUS BKT sequence finished', seconds=15)
    prompted(camera, 1)


@card_files({SETTINGS: json.dumps({'menu': {'style': 'fujimod'},
                                   'focus_bkt': {'enabled': True, 'mode': AUTO}}).encode('ascii')})
@still_capture_inputs
@walkthrough('FOCUS BKT AUTO screens in MENU STYLE FUJIMOD')
def auto_fujimod_menu(camera, guide):
    three_screens(camera, guide, 'focus-bkt-fujimod-menu')


def focus_setting(camera):
    return camera.setting_id(camera.inventory.items[camera.symbols['focus_bkt_enabled_item']])


def drive_screen(camera, guide, png):
    """The DRIVE button opens stock's DRIVE screen with FOCUS BKT after DR BKT;
    choosing it turns FOCUS BKT on, BACK keeps it and a stock mode turns it off."""
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    settings = []
    open_drive_screen(camera, guide)
    with guide.step('DRIVE lists FOCUS BKT after DR BKT'):
        for row in range(DRIVE_ROWS):
            move_to(camera, row)
            settings.append(camera.menu()['setting_id'])
            (camera.output / f'{png}-{row:02d}.png').write_bytes(camera.capture().png())
        assert settings[FOCUS_BKT_ROW] == focus_setting(camera), settings
        assert len(set(settings)) == DRIVE_ROWS, settings
    camera.return_to_shooting()
    choose_on_screen(camera, guide, 'FOCUS BKT', FOCUS_BKT_ROW, True, STILL_IMAGE)
    assert open_drive_screen(camera, guide) == FOCUS_BKT_ROW
    (camera.output / f'{png}-chosen.png').write_bytes(camera.capture().png())
    with guide.step('BACK keeps FOCUS BKT'):
        camera.press('back')
        camera.return_to_shooting()
    assert drive_state(camera) == (1, STILL_IMAGE), drive_state(camera)
    choose_on_screen(camera, guide, 'CONTINUOUS', 1, False, CONTINUOUS)
    choose_on_screen(camera, guide, 'FOCUS BKT', FOCUS_BKT_ROW, True, STILL_IMAGE)
    choose_on_screen(camera, guide, 'STILL IMAGE', 0, False, STILL_IMAGE)


@stock_menu
@still_capture_inputs
@walkthrough('Stock\'s DRIVE screen lists FOCUS BKT in MENU STYLE STOCK')
def drive_screen_stock_menu(camera, guide):
    drive_screen(camera, guide, 'focus-bkt-drive-screen-stock-menu')


@card_files({SETTINGS: json.dumps({'menu': {'style': 'fujimod'}}).encode('ascii')})
@still_capture_inputs
@walkthrough('Stock\'s DRIVE screen lists FOCUS BKT in MENU STYLE FUJIMOD')
def drive_screen_fujimod_menu(camera, guide):
    drive_screen(camera, guide, 'focus-bkt-drive-screen-fujimod-menu')


@card_files({SETTINGS: json.dumps({**STOCK_MENU, 'mods': {'hidden': [FOCALIZED_UI_KEY]}}).encode('ascii')})
@still_capture_inputs
@walkthrough('Stock\'s DRIVE screen lists FOCUS BKT with FOCALIZED UI hidden')
def drive_screen_focalized_hidden(camera, guide):
    drive_screen(camera, guide, 'focus-bkt-drive-screen-focalized-hidden')


def stock_drive_screen(camera, guide, png):
    """Hidden, FOCUS BKT leaves stock's nine DRIVE rows, wrapping as stock's do."""
    rows = DRIVE_ROWS - 1
    settings = []
    open_drive_screen(camera, guide, rows)
    with guide.step('DRIVE lists stock\'s nine modes'):
        for row in range(rows):
            move_to(camera, row, rows)
            settings.append(camera.menu()['setting_id'])
            (camera.output / f'{png}-{row:02d}.png').write_bytes(camera.capture().png())
        assert tuple(settings) == STOCK_DRIVE_SETTINGS, settings
        camera.press('down')
        camera.wait_until(lambda: drive_row(camera, rows) == 0, 'DRIVE wraps to STILL IMAGE', seconds=15)
    camera.return_to_shooting()


@card_files({SETTINGS: json.dumps({**STOCK_MENU, 'mods': {'hidden': [FEATURE_KEY]}}).encode('ascii')})
@still_capture_inputs
@walkthrough('Hidden FOCUS BKT leaves stock\'s DRIVE screen unchanged')
def drive_screen_hidden(camera, guide):
    stock_drive_screen(camera, guide, 'stock-drive-screen')


@card_files({SETTINGS: json.dumps({**STOCK_MENU, 'mods': {'hidden': [FEATURE_KEY, FOCALIZED_UI_KEY]}}).encode('ascii')})
@still_capture_inputs
@walkthrough('Hidden FOCUS BKT leaves stock\'s DRIVE screen unchanged with FOCALIZED UI hidden')
def drive_screen_hidden_focalized_hidden(camera, guide):
    stock_drive_screen(camera, guide, 'stock-drive-screen-focalized-hidden')


def q_cursor(camera):
    """Q's highlighted tile, zero-based, or None outside Q."""
    menu = camera.menu()
    if menu['pointer'] == camera.address('edit_quick_menu'):
        return menu['selected_item']['value']
    return menu['cursor'] if menu['menu_id'] == camera.catalog.grid['menu_code'] else None


def q_keys(camera, guide):
    """In Q, DOWN and RIGHT move Q's cursor. DRIVE stays."""
    camera.prepare_still_capture()
    camera.return_to_shooting()
    before = drive_state(camera)
    with guide.step('Open Q'):
        camera.press('q', navigation=True)
        camera.select_q_tile(1, 1)
    with guide.step('DOWN moves the Q cursor down'):
        camera.select_q_tile(2, 1)
    with guide.step('RIGHT moves the Q cursor right'):
        camera.select_q_tile(2, 2)
        assert q_cursor(camera) == 5, camera.menu()['pointer']
    camera.return_to_shooting()
    assert drive_state(camera) == before, (before, drive_state(camera))


def assign_down(camera, guide, function):
    """FUNCTION (Fn) SETTING: give DOWN (stock's Fn6) the stock `function`."""
    camera.return_to_shooting()
    with guide.step(t'Choose {FUNCTION_SETTING.path()}'):
        camera.select_menu_item(FUNCTION_SETTING)
    camera.open_menu_item(FUNCTION_SETTING)
    with guide.step('Choose Fn6, the DOWN button'):
        camera.until('down', lambda menu: menu['selected_item']['value'] == FN_DOWN, 7)
    camera.press('right', navigation=True)
    with guide.step('Choose its function'):
        camera.until('up', lambda menu: menu['selected_item']['value'] == function, 44)
    commit_menu_choice(camera)
    camera.return_to_shooting()


@stock_menu
@still_capture_inputs
@walkthrough('DOWN opens its own stock function and DRIVE opens the DRIVE list')
def down_function(camera, guide):
    """The X-E2S DOWN button is a stock Fn button (FUNCTION (Fn) SETTING Fn6):
    it opens the function it is given, never DRIVE."""
    camera.prepare_still_capture()
    assign_down(camera, guide, FN_FILM_SIMULATION)
    with guide.step('DOWN opens FILM SIMULATION'):
        camera.press('down')
        camera.wait_until(lambda: camera.menu()['menu_id'] == FILM_SIMULATION_MENU,
                          'DOWN opens FILM SIMULATION', seconds=15)
    camera.press('back')
    camera.return_to_shooting()
    assert open_drive_screen(camera, guide) is not None
    camera.return_to_shooting()


@stock_menu
@still_capture_inputs
@walkthrough('DOWN and RIGHT in Q move its cursor in MENU STYLE STOCK')
def q_keys_stock_menu(camera, guide):
    q_keys(camera, guide)


@card_files({SETTINGS: json.dumps({**STOCK_MENU, 'mods': {'hidden': [FOCALIZED_UI_KEY]}}).encode('ascii')})
@still_capture_inputs
@walkthrough('DOWN and RIGHT in Q move its cursor with FOCALIZED UI hidden')
def q_keys_focalized_hidden(camera, guide):
    q_keys(camera, guide)


@card_files({SETTINGS: json.dumps({'menu': {'style': 'fujimod'}}).encode('ascii')})
@still_capture_inputs
@walkthrough('DOWN and RIGHT in Q move its cursor in MENU STYLE FUJIMOD')
def q_keys_fujimod_menu(camera, guide):
    q_keys(camera, guide)


@card_files({SETTINGS: json.dumps({**STOCK_MENU, 'mods': {'hidden': [FEATURE_KEY]},
                                   'focus_bkt': {'enabled': True, 'frames': 3}}).encode('ascii')})
@still_capture_inputs
@walkthrough('Hidden FOCUS BKT leaves one frame per press')
def hidden(camera, guide):
    camera.prepare_still_capture()
    manual_focus(camera, guide)
    with guide.step('The SHOOTING MENU has no FOCUS BKT SETTING while the feature is hidden'):
        assert row_status(camera) == HIDDEN
    shoot(camera, guide, 'Shoot one frame', 1, DEFAULTS['step'])




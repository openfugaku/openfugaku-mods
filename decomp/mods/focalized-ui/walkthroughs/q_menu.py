"""Q's native transaction with GL's shared translucent tile grid."""
from contextlib import contextmanager
import json
import struct
from io import BytesIO

from PIL import Image, ImageFilter
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_capability, needs_linked, needs_stock
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.per_theme import for_stock_style
from tools.walkthroughs.target import stock_setting_ids
from tools.walkthroughs.touch import touch_down, touch_up, touch_wait
from decomp.mods.recipes.walkthroughs._fixtures import WRITABLE_CARD, loading_card
from tools.focalized_ui.frame_telemetry import FRAME_PRESENTED_ASSETS_PENDING, PHASES
from tools.focalized_ui.host_status import host_word

from .ev_function_scroll import _records_after, _written
from .hero import _input_presented, _session_counter_snapshot
from .menu_walk import _iso_current
from emulator.viewer.probe_table import ProbeTable

# The stock UI dispatcher's state: located on bodies whose dispatch table the catalog names.
DISPATCH_STATE = 'ui_dispatch_008e_actions:dispatch_state'


@walkthrough('Q retains the menu, DATE/TIME and INTERVAL TIMER', role='test')
def retains_menu(camera, guide):
    camera.press('menu', navigation=True)
    camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board),
                      'the GL menu after MENU', seconds=15)
    for target, label in ((None, 'SHOOTING MENU'),
                          (ref(menu=0x4d), 'DATE/TIME'),
                          (ref(menu=0x32), 'INTERVAL TIMER')):
        if target is not None:
            camera.open_menu_item(target)
            camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board),
                              'the GL submenu', seconds=15)
        before = camera.menu()
        camera.press('q', navigation=True)
        with guide.step('Q retains ' + label):
            assert camera.menu_is_open()
            after = camera.menu()
            assert (after['pointer'], after['cursor']) == (before['pointer'], before['cursor'])


def _owned(camera):
    return (camera.word('Focalized_sessionPhase') == 2
            and camera.word('Focalized_sessionAppChoice') == 2  # FOCALIZED_APP_Q
            and camera.focalized_ui_display.owns_display(camera.board))


def _cursor_free_build(camera):
    return 'Focalized_qSessionBegin' in camera.symbols


def _q_focus(camera):
    """Q's focused tile: GL's own on a cursor-free build, stock's cursor otherwise."""
    return camera.word('Focalized_observedQFocus') if _cursor_free_build(camera) else camera.menu()['cursor']


def _select_q_tile(camera, row, column):
    if not _cursor_free_build(camera):
        return camera.select_q_tile(row, column)
    columns = camera.catalog.grid['columns']
    target = (row - 1) * columns + column - 1
    for _ in range(camera.catalog.grid['rows'] + columns):
        tile = _q_focus(camera)
        if tile == target:
            return
        key = ('down' if tile // columns < target // columns else 'up' if tile // columns > target // columns
               else 'right' if tile % columns < target % columns else 'left')
        camera.press(key, navigation=True, capture=False)
        camera.wait_until(lambda: _q_focus(camera) != tile, 'Q focus moves', seconds=2, track_frames=False)
    raise AssertionError(f'Q focus {_q_focus(camera)} did not reach tile {target}')


def _wait_q_closed(camera, live_view):
    """Q closed back to live view as `live_view` (whether GL owned the display there) had it."""
    camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board) and
                      camera.focalized_ui_display.owns_display(camera.board) == live_view,
                      'Q closed to live view', seconds=4, track_frames=False)


@contextmanager
def _require_stock_cursor_inactive(camera):
    address = {'x70-110': 0x00f5bcc8, 'xe2-411': 0x00f7387c, 'xe2s-111': 0x00f824dc}[camera.catalog.entry['id']]
    with CallTrace(camera, {'native cursor activation': address}) as native:
        yield
    assert not native.calls, native.report()


@needs_linked('Focalized_qSessionBegin')
@walkthrough('Focalized Quick Menu applies ISO over live view', role='test')
def cursor_free_q(camera, guide):
    def press(key):
        camera.press(key, navigation=True, capture=False)

    def closed():
        return (camera.word('Focalized_sessionPhase') == 0
                and camera.render_probe()['ui_mode'] == camera.catalog.modes['record'])

    def focus(tile):
        return _owned(camera) and camera.word('Focalized_observedQFocus') == tile

    def iso():
        return camera.word(camera.symbols['ui_input_settings'] + 0x88)

    with _require_stock_cursor_inactive(camera):
        press('q')
        camera.wait_until(lambda: focus(0), 'Focalized Quick Menu opened',
                          seconds=4, track_frames=False)
        press('right')
        camera.wait_until(lambda: focus(1), 'Focalized ISO tile',
                          seconds=4, track_frames=False)
        original = _iso_current(camera)
        original_metering = iso()
        with guide.action(capture=False):
            camera.turn_control('command_control', 1)
        camera.wait_until(lambda: iso() != original_metering, 'ISO changed from the rear dial',
                          seconds=4, track_frames=False)
        changed = _iso_current(camera)
        assert changed != original, (original, changed)
        press('back')
        camera.wait_until(closed, 'Back closes Quick Menu', seconds=4, track_frames=False)
        assert _iso_current(camera) == changed, (original, changed)
        press('q')
        camera.wait_until(lambda: focus(1), 'Quick Menu reopens on the last tile',
                          seconds=4, track_frames=False)
        press('q')
        camera.wait_until(closed, 'Q closes Quick Menu', seconds=4, track_frames=False)
        with guide.step('Live view after Quick Menu retains the ISO change'):
            assert _iso_current(camera) == changed, (original, changed)


@needs_linked('Focalized_qSessionBegin')
@needs_stock('ui_translate_setting_value', 'ui_setting_get_current_profile_value_forward')
@walkthrough('Adjust LCD brightness from Quick Menu', role='test')
def lcd_brightness(camera, guide):
    from emulator.testbed.guest_calls import guest_call
    from .live_sliders import _value

    setting = camera.setting_name('UI_SETP_BRIGHTNESS')
    lcd = camera.setting_name('UI_SETP_LCD_BRIGHTNESS')

    def q_value():
        return guest_call(camera.board, camera.symbols['ui_translate_setting_value'],
                          1, camera.catalog.grid['menu_code'], setting)

    def turn(direction):
        before = _session_counter_snapshot(camera)
        with guide.action(capture=False):
            camera.turn_control('command_control', direction)
        camera.wait_until(lambda: _input_presented(camera, before), 'Q presents the dial change',
                          seconds=4, track_frames=False)

    with _require_stock_cursor_inactive(camera):
        camera.press('q', navigation=True, capture=False)
        camera.wait_until(lambda: _owned(camera), 'the Focalized Quick Menu', seconds=4)
        _select_q_tile(camera, 4, 4)
        before = q_value()
        lcd_before = _value(camera, lcd)
        turn(1)
        with guide.step('The rear dial changes LCD brightness in Q'):
            assert q_value() != before
            assert _value(camera, lcd) != lcd_before
        turn(-1)
        assert q_value() == before
        assert _value(camera, lcd) == lcd_before
        camera.press('back', navigation=True)


def _assert_default_artwork(camera):
    from tools.film_sim_recipes import DEFAULT_ELF, Firmware
    from tools.gvff import GVFF, catalog, render

    firmware = Firmware(DEFAULT_ELF)
    resources = catalog(firmware)
    screenshot = Image.open(BytesIO(camera.capture().png())).convert('RGB')
    for tile, resource in ((0, 0xff000565), (2, 0xff000572),
                           (3, 0xff0005e1), (6, 0xff0005d2)):
        entry = resources[resource]
        vector = GVFF.parse(entry.read(firmware))
        vector.paths[0].words[0] = 0
        for paint in vector.paints:
            paint.words[2:5] = [0x3f800000] * 3
        # x70_vectors_measure preserves stock's 640-unit to 720-pixel LCD
        # stretch: the catalog's 80x48 Q artwork is displayed at 90x48.
        width, height = (entry.width * 9 + 4) // 8, entry.height
        core = render(vector, size=(width, height)).getchannel('A').filter(ImageFilter.MinFilter(3))
        left = 25 + tile % 4 * 180 + (132 - width) // 2
        top = 62 + tile // 4 * 96 + (68 - height) // 2
        actual = screenshot.crop((left, top, left + width, top + height))
        ink = [pixel for alpha, pixel in zip(core.getdata(), actual.getdata()) if alpha > 250]
        missing = sum(min(pixel) < 220 for pixel in ink)
        assert missing <= max(1, len(ink) // 100), (hex(resource), missing, len(ink))


def _assert_legend(camera):
    pixels = Image.open(BytesIO(camera.capture().png())).convert('RGB')
    mean = lambda y: sum(sum(pixels.getpixel((x, y))) for x in range(26, 35)) / 27
    assert mean(433) < mean(432) * 0.7, 'the legend begins at y=433'
    assert mean(469) > mean(468) * 1.5, 'the legend ends 11 px above the bottom'
    second = pixels.crop((150, 433, 690, 469))
    assert sum(min(pixel) > 245 for pixel in second.getdata()) < 20, "stock's legend is SET alone"


def _assert_chevron_gaps(camera):
    from emulator.viewer.graphics_memory import compose_graphics
    camera.capture()
    scanout = camera.guide.report['captures'][-1]['output_metadata']['scanout']
    pixels = compose_graphics(camera.board.native.physical_inspect, 720, 480, scanout['graphics'])
    def ink(x, y):
        r, g, b, a = pixels.getpixel((x, y))
        return min(r, g, b) >= 235 and 180 <= a < 230
    left = [(x, y) for y in range(76, 117) for x in range(177, 205)
            if ink(x, y)]
    right = [(x, y) for y in range(76, 117) for x in range(337, 367)
             if ink(x, y)]
    assert left and 205 - max(x for x, _ in left) >= 5, 'left chevron separates from tile'
    assert right and min(x for x, _ in right) - 337 >= 5, 'right chevron separates from tile'


@walkthrough('Open, navigate, adjust and close the GL Q menu', role='test')
@needs_capability('touchscreen')
def controls(camera, guide):
    live_view = camera.focalized_ui_display.owns_display(camera.board)
    camera.press('q', navigation=True)
    camera.wait_until(lambda: _owned(camera), 'GL Q ownership', seconds=2, track_frames=False)
    with guide.step('Q opens the floating GL grid over live view'):
        assert camera.menu()['menu_id'] == camera.catalog.grid['menu_code']
        assert _owned(camera), dict(
            state={name: camera.word(name) for name in
                ('Focalized_sessionPhase', 'Focalized_sessionAppChoice', 'session_error', 'x70_menu_style_selected', 'session_state')},
            native=camera.menu())
        _assert_default_artwork(camera)
        _assert_legend(camera)
    camera.select_q_tile(1, 1)
    camera.press('right', navigation=True)
    with guide.step('The D-pad focuses the ISO tile'):
        assert camera.menu()['cursor'] == 1
        assert _owned(camera)
        tile = Image.open(BytesIO(camera.capture().png())).convert('RGB').crop((209,66,333,126))
        white = sum(min(pixel) > 220 for pixel in tile.getdata())
        assert 10 < white < 2000, 'ISO must show white ink without its exported bounds plate'
        _assert_chevron_gaps(camera)
    # Stock ui_input_set_iso writes this word; the rest of ui_input_settings
    # includes other live controller state (ui/record/ui_input_settings.h).
    def iso():
        return camera.word(camera.symbols['ui_input_settings'] + 0x88)

    original_iso = iso()
    with guide.action(capture=False):
        camera.turn_control('command_control', 1)
    camera.wait_until(lambda: iso() != original_iso, 'the rear dial applies ISO')
    dial_iso = iso()
    with guide.step('The rear dial changes ISO through the native Q apply path'):
        assert iso() == dial_iso and dial_iso != original_iso
        assert camera.menu()['cursor'] == 1
        assert _owned(camera)
    touch_down(camera, (197, 96))
    touch_wait(camera, 0.08)
    touch_up(camera, (197, 96))
    camera.wait_until(lambda: iso() == original_iso, 'the left chevron applies ISO')
    with guide.step('The left floating chevron changes ISO'):
        assert iso() == original_iso
        assert camera.menu()['cursor'] == 1
        assert _owned(camera)
    touch_down(camera, (345, 96))
    touch_wait(camera, 0.08)
    touch_up(camera, (345, 96))
    camera.wait_until(lambda: iso() == dial_iso, 'the right chevron restores ISO')
    with guide.step('The right floating chevron restores the previous ISO value'):
        assert iso() == dial_iso
        assert camera.menu()['cursor'] == 1
        assert _owned(camera)
    guide.report['iso_adjustment'] = dict(original=original_iso, rear_dial=dial_iso,
        left_chevron=original_iso, right_chevron=iso())
    camera.press('q', navigation=True)
    with guide.step('Q accepts and closes to live view'):
        _wait_q_closed(camera, live_view)
        assert camera.word('Focalized_sessionPhase') == 0
        assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
    camera.press('q', navigation=True)
    touch_down(camera, (631, 384))
    touch_wait(camera, 0.08)
    touch_up(camera, (631, 384))
    camera.wait_until(lambda: camera.menu()['cursor'] == 15, 'touch focus on LCD brightness')
    with guide.step('Touch focuses the last tile with its floating dial chevrons'):
        assert _owned(camera)
        assert camera.menu()['cursor'] == 15
    camera.press('back', navigation=True)
    with guide.step('BACK cancels and closes to live view'):
        _wait_q_closed(camera, live_view)
        assert camera.word('Focalized_sessionPhase') == 0
        assert camera.render_probe()['ui_mode'] == camera.catalog.modes['record']


@walkthrough('Q and MENU recover the GL UI after a runtime failure', role='test')
def failure_recovery(camera, guide):
    # Seen on a camera: after power-on Q opened stock's Q until MENU
    # had opened the menu once, and that MENU press locked the controls.
    from emulator.testbed.guest_calls import guest_call
    guest_call(camera.board, camera.symbols['FM_FocalHost_fail'], 0xfffffc18)
    # Stock keeps the keys until the failed session has closed.
    camera.wait_until(lambda: not camera.focalized_ui_display.owns_display(camera.board) and
                      camera.word('Focalized_sessionPhase') == 0, 'the failed runtime closes GL', seconds=2)
    with guide.step('Q opens the GL Q after a failure'):
        camera.press('q', navigation=True)
        camera.wait_until(lambda: _owned(camera), 'the GL Q after a failure', seconds=2)
    camera.press('back', navigation=True)
    camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0,
                      'Q closed', seconds=2)
    guest_call(camera.board, camera.symbols['FM_FocalHost_fail'], 0xfffffc18)
    # Stock keeps the keys until the failed session has closed.
    camera.wait_until(lambda: not camera.focalized_ui_display.owns_display(camera.board) and
                      camera.word('Focalized_sessionPhase') == 0, 'the failed runtime closes GL', seconds=2)
    with guide.step('MENU opens the GL menu after a failure'):
        camera.press('menu', navigation=True)
        camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board),
                          'the GL menu after a failure', seconds=2)
    camera.press('back', navigation=True)
    camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0,
                      'the menu closed', seconds=2)
    with guide.step('Q opens the GL Q after the menu, the controls unlocked'):
        camera.press('q', navigation=True)
        camera.wait_until(lambda: _owned(camera), 'the GL Q after the menu', seconds=2)


def _live_view_gaps(camera):
    """The pixels between Q's tiles: transparent over live view in GL's Q,
    stock's opaque ground in stock's Q."""
    image = Image.open(BytesIO(camera.capture().png())).convert('L')
    return [image.getpixel((x, y)) for x in range(162, 202, 4)
            for y in list(range(132, 154, 3)) + list(range(324, 346, 3))]


def _assert_over_live_view(camera, shooting):
    gaps = _live_view_gaps(camera)
    difference = sum(abs(a - b) for a, b in zip(gaps, shooting)) / len(gaps)
    assert difference < 12, ('live view behind Q', difference)


@walkthrough('Q draws over live view right after the menu closes', role='test')
def over_live_view(camera, guide):
    # Seen on a camera: Q showed live view behind it once and a solid
    # background another time. Q pressed while the menu was still closing got
    # stock's opaque Q: the frame step saw Q's root before stock left the
    # shooting display's record state and took it for a menu page.
    camera.capture()
    shooting = _live_view_gaps(camera)
    camera.press('q', navigation=True)
    camera.wait_until(lambda: _owned(camera), 'GL Q from the shooting display', seconds=2)
    with guide.step('Q opens over live view'):
        _assert_over_live_view(camera, shooting)
    camera.press('q', navigation=True)
    camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0, 'Q closed', seconds=2)
    camera.press('menu', navigation=True)
    camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board), 'the GL menu', seconds=15)
    camera.press('back', navigation=True, capture=False)
    camera.press('q', navigation=True, capture=False)
    camera.wait_until(lambda: _owned(camera), 'GL Q pressed as the menu closes', seconds=3)
    with guide.step('Q pressed as the menu closes opens over live view'):
        _assert_over_live_view(camera, shooting)


@needs_linked('Focalized_frameTelemetry')
@walkthrough('Q opens in one complete frame', role='test')
def opens_complete(camera, guide):
    # X-E2S 1.11 camera run, 2026-12-13:
    # Q opened with a transparent clear-only frame, then frames presented with
    # their artwork still pending. Each paid a full-screen translucent export.
    camera.capture()
    before = _written(camera)
    camera.press('q', navigation=True)
    camera.wait_until(lambda: _owned(camera) and _settled(camera), 'GL Q at rest', seconds=5)
    presented = [record for record in _records_after(camera, before)
                 if record['valid'] & 1 << PHASES.index('present')]
    with guide.step('Q presents no clear-only or assets-pending frame'):
        assert presented
        for record in presented:
            assert not record['flags'] & FRAME_PRESENTED_ASSETS_PENDING, record
            assert record['blended_pixels'] or record['draw_calls'] > 1, record
    camera.press('q', navigation=True)
    camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0, 'Q closed', seconds=2)


@card_files(WRITABLE_CARD)
@walkthrough('The first rear-dial step works on the first Q opening', role='test')
def first_open_dial(camera, guide):
    # Seen on a camera: the first Q dial action was lost.
    # Do not move focus or select a tile before this first physical dial step.
    from decomp.mods.recipes.walkthroughs._helpers import wait_card
    assert 'Focalized_sessionAppChoice' in camera.symbols
    wait_card(camera, count=7)
    camera.press('q', navigation=True)
    camera.wait_until(lambda: _owned(camera), 'the first GL Q opening', seconds=2)
    assert _q_focus(camera) == 0
    before = camera.word('recipes_recall_preview')
    with guide.action(capture=False):
        camera.turn_control('command_control', 1)
    camera.wait_until(lambda: camera.word('recipes_recall_preview') != before,
                      'the first rear-dial step changes the focused Q value', seconds=2)
    with guide.step('The first rear-dial step changes BASE without a focus move'):
        assert _q_focus(camera) == 0
        assert _owned(camera)
        assert camera.word('recipes_recall_preview') != before
    camera.press('back', navigation=True)


@card_files(WRITABLE_CARD)
@needs_linked('Focalized_qSessionBegin', 'recipes_recall_preview')
@walkthrough('Q steps CUSTOM SETTING through every slot before accepting or canceling', role='test')
def custom_settings_dial_transaction(camera, guide):
    from decomp.mods.recipes.walkthroughs._fixtures import FILMS, filename
    from decomp.mods.recipes.walkthroughs._helpers import current_file, shooting_film, wait_card

    preview = 'recipes_recall_preview'
    slots = len(FILMS)
    none = slots  # recipes/menu.c: Q lists C1-C7, then NONE
    wait_card(camera, count=slots)
    entry_file, entry_film = current_file(camera), shooting_film(camera)
    assert entry_file == filename(0)

    def open_q():
        camera.press('q', navigation=True)
        camera.wait_until(lambda: _owned(camera), 'GL Q is open', seconds=2)
        _select_q_tile(camera, 1, 1)

    def step(direction, slot):
        with guide.action(capture=False):
            camera.turn_control('command_control', direction)
        film = entry_film if slot == none else FILMS[slot][1]
        camera.wait_until(lambda: _owned(camera) and camera.word(preview) == slot
                          and shooting_film(camera) == film,
                          f'{"NONE" if slot == none else f"C{slot + 1}"} is previewed in Q', seconds=3)
        assert current_file(camera) == entry_file

    open_q()
    with guide.step('Two right turns of the rear dial preview C3'):
        step(1, 1)
        step(1, 2)
    with guide.step('Further right turns go through C7 and NONE back to C1'):
        for slot in (*range(3, slots), none, 0):
            step(1, slot)
    with guide.step('Turn it left through NONE and C7 back to C1'):
        for slot in (none, *range(slots - 1, -1, -1)):
            step(-1, slot)
    with guide.step('DISP/BACK restores the entry look without changing CURRENT'):
        step(1, 1)
        camera.press('back', navigation=True)
        camera.return_to_shooting()
        assert current_file(camera) == entry_file
        assert shooting_film(camera) == entry_film

    open_q()
    with guide.step('MENU/OK commits the last preview'):
        step(-1, none)
        step(-1, slots - 1)
        camera.press('menu', navigation=True)
        camera.return_to_shooting()
        wait_card(camera)
        assert current_file(camera) == filename(slots - 1)
        assert shooting_film(camera) == FILMS[slots - 1][1]


# The 16 Q tiles on the 720x480 screen, both menu styles: column x 25-157
# plus 180 a column, row y 62-130 plus 96 a row (the ISO tile B1 is
# _ISO_TILE below). Live view shows between the FUJIMOD tiles.
_Q_TILES = [(25 + 180 * column, 62 + 96 * row, 157 + 180 * column, 130 + 96 * row)
            for row in range(4) for column in range(4)]


def _value_ink(camera):
    """Q's white value ink inside each tile. Live view still settles after
    boot, and the FUJIMOD tiles are translucent over it."""
    image = Image.open(BytesIO(camera.capture().png())).convert('L')
    return [image.crop(tile).point(lambda value: 255 if value >= 235 else 0).tobytes() for tile in _Q_TILES]


def _still_ink(camera, description):
    """The value ink once two captures 0.1 s apart agree: a preview applied
    after its dial step is drawn by Q's next sample."""
    from emulator.viewer.native_menu import TICKS_PER_SECOND
    board = camera.board
    shown = _value_ink(camera)
    deadline = board.virtual_ticks + 2 * TICKS_PER_SECOND
    while board.virtual_ticks < deadline:
        target = board.virtual_ticks + TICKS_PER_SECOND // 10
        camera.wait_until(lambda: board.virtual_ticks >= target, description,
                          until_tick=target, track_frames=False)
        again = _value_ink(camera)
        if again == shown:
            return again
        shown = again
    raise AssertionError(f'{description}: the tiles kept changing')


@card_files(loading_card())
@needs_linked('recipes_recall_preview', 'recipes_qfn_preview')
@walkthrough('Q previews each CUSTOM SETTING on every tile while the SD card loads', role='test')
def custom_settings_preview_while_loading(camera, guide):
    # Seen on an X-E2S with 0.3.0: turning CUSTOM SETTING through C1..C7
    # left every other Q tile as it was. Q lists the favorites by
    # SETTINGS.JSN's cached names from REC on; a slot whose recipe the boot
    # listing had not read yet previewed nothing, and nothing applied it later.
    from decomp.mods.recipes.walkthroughs._fixtures import FILMS
    from decomp.mods.recipes.walkthroughs._helpers import shooting_film
    from emulator.viewer.native_menu import TICKS_PER_SECOND

    preview = 'recipes_recall_preview'
    none = len(FILMS)  # recipes/menu.c: Q lists C1-C7, then NONE
    cycle = (*range(1, none), none, 0)
    camera.wait_until(lambda: camera.word('labels_booting') and camera.word('names_cached'),
                      'Q lists the cached favorite names', seconds=10)
    focal = camera.word('x70_menu_style_selected') == 5  # lib/menu-setup: FUJIMOD
    entry_film = shooting_film(camera)

    def shown():
        return _owned(camera) if focal else camera.menu_is_open() and not _owned(camera)

    camera.press('q', navigation=True)
    camera.wait_until(lambda: shown() and _settled(camera), 'Q is open and at rest', seconds=3)
    # In integration mode a rear-dial turn in the first second after Q opens
    # during the SD card load reaches no Focalized UI key filter (traced
    # 2026-12-19); it is not this guide's subject.
    hold = camera.board.virtual_ticks + TICKS_PER_SECOND
    camera.wait_until(lambda: camera.board.virtual_ticks >= hold, 'Q has been open a second',
                      until_tick=hold, track_frames=False)
    if focal:
        _select_q_tile(camera, 1, 1)
    else:
        camera.select_q_tile(1, 1)

    def label(slot):
        return 'NONE' if slot == none else f'C{slot + 1}'

    def step(slot):
        with guide.action(capture=False):
            camera.turn_control('command_control', 1)
        film = entry_film if slot == none else FILMS[slot][1]
        name = label(slot)
        camera.wait_until(lambda: shown() and camera.word(preview) == slot and
                          shooting_film(camera) == film and _settled(camera),
                          f'{name} is previewed', seconds=10)
        return _still_ink(camera, f'Q shows {name} on every tile')

    assert camera.word('labels_booting'), 'the catalog finished loading before the first turn'
    loading = {}
    for slot in cycle:
        with guide.step(f'While the SD card loads, a turn to {label(slot)} shows it on every tile'):
            loading[slot] = step(slot)
    # loading_card's favorites differ in ISO, DYNAMIC RANGE and the tone, color,
    # sharpness and NR tiles: each step shows its own tiles.
    assert len({tuple(tiles) for tiles in loading.values()}) == len(cycle)
    with guide.step('Once the favorites are read, each turn shows the same tiles'):
        for slot in cycle:
            again = step(slot)
            for tile, (before, after) in enumerate(zip(loading[slot], again)):
                differing = sum(a != b for a, b in zip(before, after))
                assert differing <= 20, (f'Q tile {tile} for {label(slot)}', differing)
    camera.press('back', navigation=True)


for_stock_style(custom_settings_preview_while_loading)


# The page GL's Q app shows (enum Focalized_QPage, focalized-ui/q_assignment.h).
Q_PAGE_ROOT, Q_PAGE_ASSIGNMENT, Q_PAGE_CHOICES = 0, 1, 2


def _q_page(camera):
    if not _owned(camera):
        return None
    return camera.word('Focalized_observedQPage')


def _slot_assignment(camera, tile):
    """Tile `tile`'s function as Q's assignment transaction reports it: the
    value of its assignment setting (lib/resources qfn's composed slot)."""
    from emulator.testbed.guest_calls import guest_call
    node = guest_call(camera.board, camera.symbols['x70_qfn_native_q_slot'], tile)
    assert node, tile
    setting = camera.word(node + 8)
    return guest_call(camera.board, camera.symbols['ui_setting_current_value'], setting)


def _mod_assigned(camera, tile):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols['x70_qfn_q_assigned'], tile)


def _q_controller(camera):
    """Shooting-menu controller state (0x16 is Q taking input)."""
    return camera.word(camera.symbols[DISPATCH_STATE] + 0x8c) >> 16


def _assert_q_controller(camera):
    if _cursor_free_build(camera):
        address = camera.symbols[DISPATCH_STATE] + 0x8c
        assert camera.word(address) & 0xffff == 4
    else:
        assert _q_controller(camera) == 0x16, hex(_q_controller(camera))


def _choose(camera, guide, key, description):
    camera.press('ok', navigation=True)
    camera.wait_until(lambda: _q_page(camera) == Q_PAGE_CHOICES, 'the tile\'s choices',
                      seconds=2, track_frames=False)
    camera.press(key, navigation=True)
    with guide.step(description):
        assert _q_page(camera) == Q_PAGE_CHOICES
    camera.press('ok', navigation=True)
    camera.wait_until(lambda: _q_page(camera) == Q_PAGE_ASSIGNMENT, 'the assignment tiles',
                      seconds=2, track_frames=False)


@card_files(WRITABLE_CARD)
@needs_linked('Focalized_qSessionBegin')
@walkthrough('A long Q press opens the FocalUI assignment page with the stock cursor closed', role='test')
def cursor_free_hold(camera, guide):
    with _require_stock_cursor_inactive(camera):
        camera.hold_until('q', lambda menu: _q_page(camera) == Q_PAGE_ASSIGNMENT)
        tile = camera.word('Focalized_observedQFocus')
        original = _slot_assignment(camera, tile)
        with guide.step('Hold Q to open the assignment page'):
            assert _owned(camera)
            assert camera.menu()['cursor'] == tile

        _choose(camera, guide, 'down', 'Choose another function for the tile')
        assert _slot_assignment(camera, tile) != original
        _choose(camera, guide, 'up', 'Restore the original function')
        assert _slot_assignment(camera, tile) == original

        camera.press('back', navigation=True, capture=False)
        camera.wait_until(lambda: _q_page(camera) == Q_PAGE_ROOT, 'FocalUI Q tiles',
                          seconds=4, track_frames=False)
        camera.press('q', navigation=True, capture=False)
        camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                          'the shooting display', seconds=4, track_frames=False)


@card_files(WRITABLE_CARD)
@needs_stock(DISPATCH_STATE)
@walkthrough('Long Q opens the assignment page inside GL Q', role='test')
def long_press_editor(camera, guide):
    # GL's Q root takes the Q key: the hold pushes the assignment page while
    # stock's Q stays live under it (state 0x16), with no stock editor to back
    # out of; Q's transaction spans the page.
    from decomp.mods.recipes.walkthroughs._helpers import wait_card
    wait_card(camera, count=7)
    live_view = camera.focalized_ui_display.owns_display(camera.board)
    for origin in ('Q', 'Q again'):
        camera.press('q', navigation=True)
        camera.wait_until(lambda: _owned(camera), 'GL Q before holding Q', seconds=2)
        if origin == 'Q again':
            _select_q_tile(camera, 2, 1)
        tile = _q_focus(camera)
        native_q = camera.word('menu_cursor')
        preview = camera.word('recipes_recall_preview')
        before = _slot_assignment(camera, tile)
        def held(menu):
            assert _owned(camera), 'Q keeps GL while its page opens'
            assert camera.focalized_ui_display.owns_display(camera.board), 'stock must not flash'
            current, requested, presented = (host_word(camera, name) for name in
                ('laid_out', 'requested', 'presented'))
            return _q_page(camera) == Q_PAGE_ASSIGNMENT and current == requested == presented
        camera.hold_until('q', held)
        with guide.step(f'Long Q from {origin} opens the assignment page and stays after release'):
            assert _q_page(camera) == Q_PAGE_ASSIGNMENT
            assert camera.focalized_ui_display.owns_display(camera.board)
            _assert_q_controller(camera)
            assert camera.word('menu_cursor') == native_q
            assert camera.word('recipes_recall_preview') == preview
        _choose(camera, guide, 'down', 'Choose another function for the tile')
        changed = _slot_assignment(camera, tile)
        with guide.step('The page applies the function in Q\'s transaction'):
            assert changed != before, (tile, before)
            _assert_q_controller(camera)
        _choose(camera, guide, 'up', 'Choose the original function again')
        with guide.step('The original function is restored'):
            assert _slot_assignment(camera, tile) == before
        camera.press('back', navigation=True)
        camera.wait_until(lambda: _q_page(camera) == Q_PAGE_ROOT, 'GL Q after the page',
                          seconds=2, track_frames=False)
        with guide.step('BACK returns to GL Q with its value preview intact'):
            assert _owned(camera)
            _assert_q_controller(camera)
            assert camera.word('recipes_recall_preview') == preview
            assert _q_focus(camera) == tile
        camera.press('q', navigation=True)
        with guide.step('Q closes to live view'):
            _wait_q_closed(camera, live_view)


def _assign_on_page(camera, guide, tile, key, description):
    """Open Q at `tile`, choose the function `key` moves to on its assignment
    page, and close Q with a short Q press; returns the tile's function."""
    camera.press('q', navigation=True)
    camera.wait_until(lambda: _owned(camera), 'GL Q', seconds=2)
    _select_q_tile(camera, tile // 4 + 1, tile % 4 + 1)
    camera.hold_until('q', lambda menu: _q_page(camera) == Q_PAGE_ASSIGNMENT)
    _choose(camera, guide, key, description)
    staged = _slot_assignment(camera, tile), _mod_assigned(camera, tile)
    camera.press('back', navigation=True)
    camera.wait_until(lambda: _q_page(camera) == Q_PAGE_ROOT, 'GL Q after the page',
                      seconds=2, track_frames=False)
    camera.press('q', navigation=True)
    assert camera.focalized_ui_menu.closed(camera.board)
    return staged


def _slot_choices(camera, tile):
    """The keys of tile `tile`'s assignment choices, in the page's order (its
    composed slot's choice rows); lib/resources qfn appends the enrolled mod
    functions after stock's."""
    from emulator.testbed.guest_calls import guest_call
    node = guest_call(camera.board, camera.symbols['x70_qfn_native_q_slot'], tile)
    children, keys = camera.word(node + 0x18), []
    while (key := camera.word(children + 8 * len(keys))) != 0x7ffffffe:
        keys.append(key)
    return keys


@card_files(WRITABLE_CARD)
@walkthrough('A mod function chosen on the Q assignment page survives Q close', role='test')
def assign_mod_function(camera, guide):
    # Tile A1 holds RECIPES, an enrolled mod function. Functions chosen on
    # the page join Q's transaction, which a short Q press commits.
    from decomp.mods.recipes.walkthroughs._helpers import wait_card
    wait_card(camera, count=7)
    keys, recipes = _slot_choices(camera, 0), _slot_assignment(camera, 0)
    recipes_index = keys.index(recipes)
    assert recipes_index > 0, (keys, recipes)
    previous_function = keys[recipes_index - 1]
    after = _assign_on_page(camera, guide, 0, 'up', 'Choose the function before RECIPES')
    with guide.step('Q closes with A1 reassigned'):
        assert after[0] == previous_function, (after, keys)
        assert _slot_assignment(camera, 0) == previous_function
    guide.report['mod_assignment'] = dict(keys=keys, recipes=recipes, after=after[0],
                                          assigned_owner=after[1])
    again = _assign_on_page(camera, guide, 0, 'down', 'Choose RECIPES again')
    with guide.step('Q closes and keeps RECIPES on A1'):
        assert again[0] == recipes
        assert again[1]
        assert _slot_assignment(camera, 0) == recipes
        assert _mod_assigned(camera, 0) == again[1]


# The ISO tile (B1) spans x 205-337 and y 62-130; one value is one tile width.
_ISO_TILE = (205, 62, 337, 130)
_ISO_PITCH = 132
# Content follows the finger from the pan threshold (10 pt,
# touch_params_x70_110.c): the pan waits for the screen-edge pan to fail.
_PAN_THRESHOLD = 18


def _travel(values):
    """Finger travel that moves the strip by `values` of a value."""
    return round(values * _ISO_PITCH) + _PAN_THRESHOLD


def _drag_still(camera, start, end):
    """Drag in 10 reports, then hold still past release_still_ms so the tile
    is released at rest between two values."""
    from tools.walkthroughs.touch import touch_drag, touch_up, touch_wait
    points = [(round(start[0] + (end[0] - start[0]) * i / 10),
               round(start[1] + (end[1] - start[1]) * i / 10)) for i in range(1, 11)]
    touch_drag(camera, start, points, interval=.015)
    touch_wait(camera, .15)
    before_release = _session_counter_snapshot(camera)
    touch_up(camera, end)
    camera.wait_until(lambda: _input_presented(camera, before_release) and _settled(camera),
                      'Q presents the settled touch release', track_frames=False)


def _settled(camera):
    return not camera.word(camera.symbols['FM_FocalHost_animationRunning'])


def _tile_pixels(camera, box):
    return Image.open(BytesIO(camera.capture().png())).convert('RGB').crop(box)


def _assert_same_pixels(first, second, label):
    pairs = list(zip(first.getdata(), second.getdata()))
    differing = sum(max(abs(a - b) for a, b in zip(x, y)) > 24 for x, y in pairs)
    assert differing <= len(pairs) // 200, (label, differing, len(pairs))


@walkthrough('Drag a Q tile sideways to scroll its values', role='test')
@needs_capability('touchscreen')
def drag_values(camera, guide):
    def iso():
        return camera.word(camera.symbols['ui_input_settings'] + 0x88)

    camera.press('q', navigation=True)
    camera.wait_until(lambda: _owned(camera), 'GL Q ownership', seconds=2, track_frames=False)
    assert camera.menu()['cursor'] == 0
    # ISO starts at its last value: the strip has values only to its left.
    original = iso()
    y = (_ISO_TILE[1] + _ISO_TILE[3]) // 2

    _drag_still(camera, (230, y), (230 + _travel(.6), y))
    camera.wait_until(lambda: iso() != original and _settled(camera),
                      'the ISO tile settles on its previous value')
    stepped = iso()
    with guide.step('Dragging the ISO tile right past half a value focuses it and settles on the previous ISO'):
        assert camera.menu()['cursor'] == 1
        assert _owned(camera)
        assert iso() == stepped != original
        dragged = _tile_pixels(camera, _ISO_TILE)

    _drag_still(camera, (230, y), (230 + _travel(.4), y))
    camera.wait_until(lambda: _settled(camera), 'the ISO tile settles')
    with guide.step('A release short of half a value returns to the same ISO'):
        assert iso() == stepped
        assert camera.menu()['cursor'] == 1
        _assert_same_pixels(dragged, _tile_pixels(camera, _ISO_TILE), 'ISO tile after a short drag')

    _drag_still(camera, (300, y), (300 - _travel(.6), y))
    camera.wait_until(lambda: iso() == original and _settled(camera),
                      'the ISO tile settles on its next value')
    with guide.step('Dragging left past half a value settles on the next ISO'):
        assert iso() == original
        assert camera.menu()['cursor'] == 1

    _drag_still(camera, (451, y), (451, y + 110))
    camera.wait_until(lambda: _settled(camera), 'the Q grid settles')
    with guide.step('A vertical drag on a tile changes neither focus nor values'):
        assert iso() == original
        assert camera.menu()['cursor'] == 1
        assert _owned(camera)

    with guide.action(capture=False):
        camera.turn_control('command_control', -1)
    camera.wait_until(lambda: iso() == stepped and _settled(camera),
                      'the rear dial reaches the dragged ISO')
    with guide.step('The rear dial steps to the same ISO, shown where the drag settled'):
        assert iso() == stepped
        _assert_same_pixels(dragged, _tile_pixels(camera, _ISO_TILE), 'settled ISO tile')
    with guide.action(capture=False):
        camera.turn_control('command_control', 1)
    camera.wait_until(lambda: iso() == original and _settled(camera), 'the rear dial restores ISO')
    camera.press('back', navigation=True)
    with guide.step('BACK closes Q to live view'):
        assert camera.word('Focalized_sessionPhase') == 0




def _observe_q_open(camera):
    """Entries to stock's execution request (0x010704bc) with their caller, and
    to the hold handler (ui_state_008e_event_2f_state_17_00fe1ee8) that opens
    stock's own editor."""
    from fujimod.emulator import registers
    request, hold = [], []
    def observe_request(cpu):
        request.append(cpu.reg_read(registers.LR) & ~1)
    def observe_hold(cpu):
        hold.append(cpu.reg_read(registers.LR) & ~1)
    for name, observer in (('ui_request_execution1f_kind1_value', observe_request),
                           ('ui_state_008e_event_2f_state_17_00fe1ee8', observe_hold)):
        address = camera.symbols[name]
        for alias in (0, 0x40000000):
            camera._probes.setdefault(address + alias, [])
            camera.__dict__.setdefault('_observation_probes', ProbeTable()).setdefault(
                address + alias, []).append(observer)
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    return request, hold


@card_files(WRITABLE_CARD)
@needs_stock(DISPATCH_STATE)
@walkthrough('A long Q press from live view opens the assignment page', role='test')
def hold_from_live_view(camera, guide):
    # From the shooting display stock's Q press starts its 1.5 s timer; the
    # expiry posts UI_EVT_TO_QUICK_MENU, whose stock handler opens stock's own
    # Q editor. GL takes that event, opens stock's Q with the release's
    # execution request, and shows the page while the key is down: stock's Q
    # stays live at state 0x16 for the value and close calls.
    from decomp.mods.recipes.walkthroughs._helpers import wait_card
    wait_card(camera, count=7)
    live_view = camera.focalized_ui_display.owns_display(camera.board)
    setup = camera.symbols[DISPATCH_STATE] + 0x90
    request, hold = _observe_q_open(camera)
    direct_q = _cursor_free_build(camera)
    if direct_q:
        with _require_stock_cursor_inactive(camera):
            camera.hold_until('q', lambda menu: _q_page(camera) == Q_PAGE_ASSIGNMENT)
        tile = camera.word('Focalized_observedQFocus')
    else:
        camera.hold_until('q', lambda menu: _q_page(camera) == Q_PAGE_ASSIGNMENT)
        tile = camera.word(camera.symbols['menu_cursor'] + 8) & 15
    before = _slot_assignment(camera, tile)
    with guide.step("Holding Q from live view opens the page, not stock's editor"):
        assert _q_page(camera) == Q_PAGE_ASSIGNMENT
        assert camera.menu()['cursor'] == tile, (camera.menu()['cursor'], tile)
        assert _owned(camera)
        assert camera.focalized_ui_display.owns_display(camera.board)
        _assert_q_controller(camera)
        assert camera.word(setup) == 0, hex(camera.word(setup))
        assert not hold, hold
        if direct_q:
            assert not request, request
        else:
            direct = camera.symbols['Focalized_directQOpen'] & ~0x40000000
            assert len(request) == 1, request
            assert 0 < (request[0] & ~0x40000000) - direct < 0x200, (hex(request[0]), hex(direct))
    _choose(camera, guide, 'down', 'Choose another function for the tile')
    with guide.step("The page applies the function in Q's transaction"):
        assert _slot_assignment(camera, tile) != before
        _assert_q_controller(camera)
    _choose(camera, guide, 'up', 'Choose the original function again')
    with guide.step('The original function is restored'):
        assert _slot_assignment(camera, tile) == before
    camera.press('back', navigation=True)
    camera.wait_until(lambda: _q_page(camera) == Q_PAGE_ROOT, 'GL Q after the page',
                      seconds=2, track_frames=False)
    with guide.step("BACK returns to Q's tiles"):
        assert _owned(camera)
        _assert_q_controller(camera)
    camera.press('q', navigation=True)
    with guide.step('Q closes to live view'):
        _wait_q_closed(camera, live_view)


def _stock_q_frame(camera):
    frame = camera.board.scanout(camera.osd_memory.lcd_instance() or 0, png=False)
    return frame.rgb.astype('int16')


@walkthrough('Stock Q keeps its panel while FLASH MODE scrolls quickly', role='test')
def stock_q_fast_scroll(camera, guide):
    # Seen on a camera: turning the rear dial quickly on
    # FLASH MODE in stock's Q flashed live view through the panel. A hidden GL
    # render posted to VGLIB also presented stock's OSD while UILIB was still
    # rebuilding it: a half-drawn Q, transparent where nothing was drawn yet.
    import numpy
    from emulator.viewer.native_menu import TICKS_PER_SECOND
    from tools.walkthroughs.menu_style import choose
    from tools.walkthroughs.waits import wait_until
    camera.press('menu', navigation=True)
    camera.wait_until(lambda: camera.menu_is_open(), 'the menu', seconds=15)
    choose(camera, guide, 0)
    camera.return_to_shooting()
    camera.press('q', navigation=True)
    assert camera.word('x70_menu_style_selected') == 0 and not _owned(camera)
    camera.select_q_tile(4, 3)
    board, tick = camera.board, TICKS_PER_SECOND // 1000

    def run_ms(milliseconds):
        target = board.virtual_ticks + milliseconds * tick
        wait_until(camera, lambda: board.virtual_ticks >= target, 'time', until_tick=target)

    run_ms(300)
    settled = _stock_q_frame(camera)
    frames = []
    with guide.action(capture=False):
        for step in [1] * 12 + [-1] * 11:
            camera.turn_control('command_control', step)
            for _ in range(10):
                run_ms(4)
                frames.append(_stock_q_frame(camera))
    run_ms(300)
    final = _stock_q_frame(camera)
    ys, xs = numpy.nonzero(numpy.abs(final - settled).max(axis=2) > 16)
    assert len(xs), 'FLASH MODE did not change'
    tile = (slice(ys.min() - 8, ys.max() + 9), slice(xs.min() - 8, xs.max() + 9))
    assert (ys.max() - ys.min()) * (xs.max() - xs.min()) < 720 * 480 // 16, 'more than the FLASH MODE tile changed'
    mask = numpy.ones(settled.shape[:2], bool)
    mask[tile] = False
    with guide.step('Every frame while FLASH MODE scrolls shows the whole stock Q'):
        broken = [i for i, frame in enumerate(frames)
                  if (numpy.abs(frame - settled).max(axis=2)[mask] > 16).mean() > 0.001]
        assert not broken, ('stock Q frames with missing panel', len(broken), broken[:5])


def _wait_seconds(camera, seconds):
    from emulator.viewer.native_menu import TICKS_PER_SECOND
    target = camera.board.virtual_ticks + round(seconds * TICKS_PER_SECOND)
    camera.wait_until(lambda: camera.board.virtual_ticks >= target, 'camera time', seconds=seconds + 1,
                      until_tick=target, track_frames=False)


@needs_linked('Focalized_qSessionBegin')
@walkthrough('A brief Q press keeps Focal Q open on its tiles', role='test')
def brief_q_stays_open(camera, guide):
    # Seen on a camera: a brief physical Q opened Focal's
    # Q on its tiles, and it closed to REC by itself about 2 s later.
    # A finger's press: Q down for 150 ms. hold_until releases only at its
    # next poll, which can be seconds later.
    camera.hold_key('q', 0.15)
    camera.wait_until(lambda: _owned(camera), 'Focal Q', seconds=4, track_frames=False)
    with guide.step('Q stays open on its tiles for 5 s with no key'):
        for second in range(5):
            _wait_seconds(camera, 1)
            assert _q_page(camera) == Q_PAGE_ROOT, (second, _q_page(camera), camera.word('Focalized_sessionPhase'))
    camera.press('back', navigation=True, capture=False)
    camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0, 'Q closed', seconds=4, track_frames=False)


@walkthrough('The screen crawl captures every Q tile after a REC list', role='test')
def crawl_captures_q_after_rec_list(camera, guide):
    """After the UP key's list, Focal presents Q's LCD BRIGHTNESS tile in a window stock's front-buffer
    pointer does not name (X-E2S 1.11): the crawl captures what the LCD scans out, so each tile's
    capture shows that tile focused."""
    from tools.walkthroughs import screen_crawl

    device = screen_crawl.EmulatorDevice(camera)
    report = screen_crawl.Crawl(device, camera.symbols, guide.output / 'crawl', parts=('rec', 'q'),
                                rec_keys=('up',), log=lambda line: None,
                                **screen_crawl.body_options(camera.catalog)).run()
    with guide.step('Every Q tile is captured with its own focus'):
        assert report['error'] is None, report['error']
        tiles = [screen for screen in report['screens'] if screen['kind'] == 'q']
        assert len(tiles) == 16, [screen['name'] for screen in tiles]
        assert not [screen['name'] for screen in tiles if screen['capture'].get('same_as_previous')]
        assert len({screen['capture']['sha256'] for screen in tiles}) == 16


# struct Focalized_QValues (focal_q_menu.h): setting, count, current, keys.
Q_TILES = 16
Q_VALUES = 64
Q_VALUES_BYTES = 4 * (3 + Q_VALUES)
STOCK_SHOOTING = 2  # FOCALIZED_STOCK_SHOOTING
SELF_TIMER_OFF = 2  # UI_SETP_SELFTIMER's key for OFF


class _QReader:
    """Reads Q's tiles, and which screen stock shows, through the mod's own functions."""

    def __init__(self, camera):
        self.camera = camera

    def call(self, name, *arguments):
        from emulator.testbed.guest_calls import guest_call
        return guest_call(self.camera.board, self.camera.symbols[name], *arguments) & 0xffffffff

    def _read(self, name, size, *arguments):
        memory = self.call('x70_spare_memory_reserve', size, 4)
        assert memory, 'no spare memory for ' + name
        try:
            self.call(name, *arguments, memory)
            return self.camera.board.read_memory(memory, size, 0)
        finally:
            self.call('x70_spare_memory_release', memory)

    def tile(self, index):
        """The tile's setting, its choices and the one Q shows as current."""
        words = struct.unpack(f'<{3 + Q_VALUES}I', self._read('Focalized_QValues', Q_VALUES_BYTES, index))
        setting, count, current = words[:3]
        keys = words[3:3 + count]
        return dict(tile=index, setting=setting, keys=keys, key=keys[current] if current < count else None)

    def stored(self, setting):
        """The value stock holds for a setting, without the choices a mod adds."""
        return self.call('x70_settings_current_stock', setting)

    def stock_screen(self):
        return struct.unpack('<I', self._read('Focalized_stockClassify', 24)[:4])[0]


def _every_tile_values(reader):
    return {index: (tile['setting'], tile['key'], reader.stored(tile['setting']))
            for index in range(Q_TILES) for tile in (reader.tile(index),)}


@card_files(WRITABLE_CARD)
@needs_linked('Focalized_qSessionBegin', 'Focalized_QValues', 'Focalized_stockClassify',
              'x70_settings_current_stock', 'x70_spare_memory_reserve', 'x70_spare_memory_release')
@walkthrough('Change every Q tile, then find each value again after a restart', role='test')
def every_tile_after_restart(camera, guide):
    from decomp.mods.recipes.walkthroughs._helpers import wait_card
    self_timer = stock_setting_ids(camera.catalog.entry['id'])['UI_SETP_SELFTIMER']
    reader, steps, unchanged = _QReader(camera), [], []
    guide.report['q_tiles'] = steps

    def open_q():
        camera.press('q', navigation=True, capture=False)
        camera.wait_until(lambda: _owned(camera), 'Focal Q', seconds=4, track_frames=False)

    def accept():
        camera.press('ok', navigation=True, capture=False)
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0, 'MENU/OK closes Q',
                          seconds=4, track_frames=False)

    def values():
        # recipes puts its CUSTOM SETTING list in the tile once stock's Q tree is in use.
        open_q()
        shown = _every_tile_values(_QReader(camera))
        camera.press('back', navigation=True, capture=False)
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0, 'BACK closes Q',
                          seconds=4, track_frames=False)
        return shown

    def step(index):
        _select_q_tile(camera, index // 4 + 1, index % 4 + 1)
        before = reader.tile(index)
        stored = reader.stored(before['setting'])
        shown = _session_counter_snapshot(camera)
        with guide.action(capture=False):
            camera.turn_control('command_control', 1)
        camera.wait_until(lambda: _input_presented(camera, shown), f'Q shows tile {index} after the dial',
                          seconds=4, track_frames=False)
        after = reader.tile(index)
        keys = before['keys']
        expected = keys[(keys.index(before['key']) + 1) % len(keys)] if before['key'] in keys else None
        row = dict(tile=index, setting=before['setting'], choices=list(keys), before=before['key'],
                   expected=expected, after=after['key'], stored_before=stored,
                   stored_after=reader.stored(before['setting']), stock_screen=reader.stock_screen())
        steps.append(row)
        print('Q tile', row, flush=True)
        if len(keys) < 2 or after['key'] != expected:
            unchanged.append(row)

    with _require_stock_cursor_inactive(camera):
        wait_card(camera, count=7)
        # CUSTOM SETTING replaces the other tiles' values, so it is accepted first.
        open_q()
        step(0)
        accept()
        open_q()
        for index in range(1, Q_TILES):
            step(index)
        accept()
        saved = values()
    with guide.step('The rear dial steps every tile to its next choice'):
        assert len({row['setting'] for row in steps}) == Q_TILES, [row['setting'] for row in steps]
        assert not unchanged, unchanged
    with guide.step('Stock stays on the shooting display while Q is open'):
        assert all(row['stock_screen'] == STOCK_SHOOTING for row in steps), steps
    with guide.step('Q keeps every value after it closes'):
        lost = {row['tile']: (row['expected'], saved[row['tile']]) for row in steps
                if saved[row['tile']][1] != row['expected']}
        assert not lost, lost
    _wait_seconds(camera, 3)  # SETTINGS.JSN and CURRENT are written after a delay.
    with guide.fixture('Turn POWER off and on with the same SD card'):
        camera.power_cycle()
    wait_card(camera, count=7)
    with guide.step('Every tile but the self-timer has the same value after the restart'):
        restarted = values()
        # Stock turns the self-timer off with the camera; every other value stays.
        timers = [index for index, (setting, _, _) in saved.items() if setting == self_timer]
        kept = {index: value for index, value in saved.items() if index not in timers}
        changed = {index: (value, restarted[index]) for index, value in kept.items() if value != restarted[index]}
        guide.report['q_tiles_after_restart'] = {str(index): list(value) for index, value in restarted.items()}
        assert not changed, changed
    with guide.step('The self-timer is off after the restart, as stock leaves it'):
        assert timers, saved
        assert all(restarted[index][:2] == (self_timer, SELF_TIMER_OFF) for index in timers), restarted


@needs_capability('viewfinder')
@needs_stock('usb_debug_event_name_callback')
@needs_linked('Focalized_qSessionBegin', 'Focalized_stockClassify',
              'x70_spare_memory_reserve', 'x70_spare_memory_release')
@walkthrough("Stock's Q stays closed when Q moves from the viewfinder to the LCD", role='test')
def viewfinder_to_lcd(camera, guide):
    from .eye_sensor_switch import _eye_sensor
    reader, screens = _QReader(camera), []
    words = reader.call('x70_spare_memory_reserve', 16, 4)
    assert words, 'no spare memory for the debug words'

    def sample(place):
        screens.append((place, reader.stock_screen(), _owned(camera)))

    try:
        _eye_sensor(camera, words, 'ON')
        _wait_seconds(camera, 1.5)
        # No capture while the viewfinder shows: captures read the LCD.
        camera.press('q', navigation=True, capture=False)
        camera.wait_until(lambda: _owned(camera), 'Focal Q in the viewfinder', seconds=4, track_frames=False)
        sample('viewfinder')
        _eye_sensor(camera, words, 'OFF')
        for seconds in (0.3, 0.7, 1.5):
            _wait_seconds(camera, seconds)
            sample('LCD')
        guide.report['q_screens'] = screens
        with guide.step('Focal keeps Q open and stock stays on the shooting display'):
            assert all(stock == STOCK_SHOOTING and owned for _, stock, owned in screens), screens
        camera.press('back', navigation=True, capture=False)
        camera.wait_until(lambda: camera.word('Focalized_sessionPhase') == 0, 'BACK closes Q',
                          seconds=4, track_frames=False)
    finally:
        reader.call('x70_spare_memory_release', words)

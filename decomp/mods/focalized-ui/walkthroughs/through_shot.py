"""Focal keeps the shooting display through a shot.

A half-press, the self-timer, the capture and the image review each change
stock's record state, and Focal took every change for a stock screen: it gave
the panel to stock at the half-press and took it back after the shot. Now
Focal draws those screens from stock's own OSD, as it draws live view.

Every frame Focal puts on the panel is compared with the stock screen it
stands for, item by item as stock published it: an item missing is a partial
frame, drawing outside every item is a stale one, and a stock screen that
Focal has not shown after LATE_MS is a late one. Stock's warnings are items of
those screens, so one that Focal hides is an item missing. A capture's
blackout is an empty screen, and must be empty.
"""
from collections import deque
from functools import cached_property

import numpy as np

from emulator.viewer.probe_table import ProbeTable
from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.host_status import host_status_addresses
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.progress import TICKS_PER_SECOND

from decomp.mods.focalized_ui.walkthroughs._osd_frame import (
    CAPTURE_CROSS, CAPTURE_HEADER, capture_frame_pointer, copied_lists, read_at)

DISP_MODE = 0xf0       # ui_input_settings: the REC display mode
SHUTTER_SPEED = 0xb0
OWNER_DISP = 8         # the X-E2S owner's display mode
OSD_GROUP, LAYER_CHANNEL, STOCK_CHANNEL = 1, 3, 0
SAMPLE_TICKS = TICKS_PER_SECOND // 250
WIDTH, HEIGHT = 720, 480
ARTWORK, IMAGE, TEXT = 1, 3, 4  # fm_osd_capture.h
CLEAR = 1              # the layer's alpha where it draws nothing
EDGE = 3               # antialiasing and rounding around an item, pixels
# Stock publishes a screen and Focal lays it out and draws it on its next
# frames: 20 to 60 ms in the emulator.
LATE_MS = 150
# The record state (record_transition_state): live view, capture, held review.
RECORD_STATE, LIVE_VIEW, CAPTURE, REVIEW = 0x8c, 4, 9, 10
# Emulator, stock's own path: 1 to 5.4 ms, and 872 to 874 ms on the X-E2S, 841
# to 921 ms on the X70.
LAG_MS, RETURN_MS, RELEASED_MS = 12, 950, 100
HANDOVER_MS = 120
# As in lib/still-passes' stacked_effects.
UI_WAIT_MS = 100
PROCESSING_EFFECTS = (('halation_strength_item', 3, 'STRONG'), ('clarity_item', 3, '+2'),
                      ('smooth_skin_item', 2, 'STRONG'), ('light_leaks_level_item', 2, 'STRONG'))


class EntryProbe:
    """Calls self._hit(cpu) at each entry to self.routine while entered."""

    def __enter__(self):
        camera = self.camera
        camera._probes.setdefault(self.routine, [])
        camera.__dict__.setdefault('_observation_probes', ProbeTable()).setdefault(self.routine, []).append(self._hit)
        if camera.board.instruction_observer is None:
            camera.board.instruction_observer = camera._breakpoint
        self._refresh()
        return self

    def __exit__(self, *exc):
        camera = self.camera
        callbacks = camera._observation_probes.get(self.routine, [])
        if self._hit in callbacks:
            callbacks.remove(self._hit)
        if not callbacks:
            camera._observation_probes.pop(self.routine, None)
            if not camera._probes.get(self.routine):
                camera._probes.pop(self.routine, None)
        self._refresh()
        return False

    def _refresh(self):
        for core in (0, 1):
            self.camera.board.native.instruction_points(core, sorted(self.camera._probes))


def advance(camera, ticks):
    target = camera.board.virtual_ticks + ticks
    camera.wait_until(lambda: camera.board.virtual_ticks >= target, 'the next sample',
                      seconds=ticks / TICKS_PER_SECOND + 1, until_tick=target)


def wait_ms(camera, milliseconds):
    advance(camera, milliseconds * TICKS_PER_SECOND // 1000)


def channels(camera):
    """{channel: source} of the LCD's enabled OSD windows. The other graphics
    group shows the reviewed photo."""
    instance = camera.board.scanout_state()['instances'][camera.osd_memory.lcd_instance() or 1]
    return {c['channel']: int(c['source'], 0) if isinstance(c['source'], str) else c['source']
            for layer in instance['graphics'] if layer['layer'] == OSD_GROUP
            for c in layer['channels'] if c['enabled'] and c['configured']}


def boxes(item):
    """The item's visible box, or None. Stock shows an image in its own window."""
    left, top, right, bottom = item['clip']
    left, top = max(left, item['x'], 0), max(top, item['y'], 0)
    right = min(right, item['x'] + item['width'], WIDTH)
    bottom = min(bottom, item['y'] + item['height'], HEIGHT)
    if right <= left or bottom <= top:
        return None
    return left, top, right, bottom


def screen_shown(camera):
    """The newest stock screen, with its crosses' boxes."""
    screen = copied_lists(camera)
    raw = read_at(camera.board, capture_frame_pointer(camera) + CAPTURE_HEADER.size,
                  screen['cross_count'] * CAPTURE_CROSS.size)
    screen['crosses'] = [cross[:4] for cross in CAPTURE_CROSS.iter_unpack(raw)]
    return screen


def clear(outside, left, top, right, bottom):
    outside[max(top - EDGE, 0):max(bottom + EDGE, 0), max(left - EDGE, 0):max(right + EDGE, 0)] = False


class Artwork:
    """What stock's artwork shows in an item's colors: a space in a row of
    digits is a plate that stock paints transparent."""

    def __init__(self, camera):
        self.catalog, self.inks = camera.catalog, {}

    @cached_property
    def stock(self):
        from emulator.viewer.catalog_resources import stock
        from tools.gvff import catalog_from_layout
        image = stock(self.catalog)[0]
        return image, catalog_from_layout(image, self.catalog.bitmap_catalog)

    def shows(self, item):
        """Whether any of the artwork's black, white and red placeholders has
        a visible color in the item."""
        identifier = item['identifier']
        if identifier not in self.inks:
            from tools.gvff import render
            image, entries = self.stock
            picture = np.asarray(render(entries[int(identifier, 16)].read(image)))
            solid = picture[picture[:, :, 3] > 128]
            red = (solid[:, 0] > 128) & (solid[:, 1] < 128)
            white = solid[:, 1] >= 128
            self.inks[identifier] = [bool(ink.any()) for ink in (~red & ~white, white, red)]
        return any(ink and color[3] for ink, color in
                   zip(self.inks[identifier], item['components_high_to_low']))


def shows(item, artwork):
    if item['type'] == IMAGE:
        return False       # in its own window
    if item['type'] == ARTWORK:
        return artwork.shows(item)
    return any(color[3] for color in item['components_high_to_low'])


def mismatch(drawn, screen, artwork):
    """What Focal's frame lacks or has too much of for the stock screen."""
    outside = drawn.copy()
    missing = []
    for item in screen['objects']:
        box = boxes(item)
        if box is None:
            continue
        left, top, right, bottom = box
        # Room for a line's words: the plate behind them is stock's artwork, items of its own.
        clear(outside, *((0, top, WIDTH, bottom) if item['type'] == TEXT else box))
        if shows(item, artwork) and not drawn[top:bottom, left:right].any():
            missing.append((item['identifier'], *box))
    for cross in screen['crosses']:
        clear(outside, *cross)
    return missing, int(outside.sum())


class Panel:
    """Focal's frames on the panel against stock's screens."""

    def __init__(self, camera):
        self.camera, self.start = camera, camera.board.virtual_ticks
        self.screens, self.source, self.shown, self.wrong_since = deque(maxlen=4), None, None, None
        self.scenes, self.handovers, self.wrong, self.late, self.flips = {}, [], [], [], 0
        self.generation = self.current = None
        self.artwork, self.texts = Artwork(camera), set()

    def ms(self):
        return (self.camera.board.virtual_ticks - self.start) * 1000 // TICKS_PER_SECOND

    def _drawn(self, source):
        raw = self.camera.board.read_memory(source, WIDTH * HEIGHT * 4, 0)
        return np.frombuffer(raw, dtype=np.uint8).reshape(HEIGHT, WIDTH, 4)[:, :, 0] > CLEAR

    def sample(self):
        camera = self.camera
        self.scenes.setdefault(camera.render_probe()['current_page'], self.ms())
        frame = capture_frame_pointer(camera)
        if frame and camera.word(frame) != self.generation:
            screen = screen_shown(camera)
            self.generation = screen['generation']
            self.screens.append((self.ms(), screen))
            self.texts.update(screen['texts'])
        shown = channels(camera)
        if LAYER_CHANNEL not in shown or STOCK_CHANNEL in shown:
            self.handovers.append((self.ms(), sorted(shown)))
            self.source = None
            return
        if shown[LAYER_CHANNEL] != self.source:
            self.source = shown[LAYER_CHANNEL]
            self.shown = self._drawn(self.source)
            self.flips += 1
            results = [mismatch(self.shown, screen, self.artwork) for _, screen in self.screens]
            if results and not any(not missing and not outside for missing, outside in results):
                self.wrong.append((self.ms(), self.generation, results[-1]))
            self.current = None
        if self.screens and self.current != self.generation:
            since, screen = self.screens[-1]
            missing, outside = mismatch(self.shown, screen, self.artwork)
            if not missing and not outside:
                self.current = self.generation
            elif self.ms() - since > LATE_MS:
                self.late.append((self.ms(), self.generation, (missing, outside)))
                self.current = self.generation

    def run(self, milliseconds):
        end = self.camera.board.virtual_ticks + milliseconds * TICKS_PER_SECOND // 1000
        while self.camera.board.virtual_ticks < end:
            advance(self.camera, SAMPLE_TICKS)
            self.sample()

    def check(self):
        assert self.flips, 'Focal drew no frame'
        assert not self.handovers, ('the panel left Focal (ms, windows)', self.handovers[:8])
        assert not self.wrong, ('a frame on the panel matches no stock screen '
                                '(ms, screen, (items missing, pixels outside every item))', self.wrong[:8])
        assert not self.late, ("stock's screen was not on the panel in time "
                               '(ms, screen, (items missing, pixels outside every item))', self.late[:8])


def ready(camera, mode='afs'):
    camera.return_to_shooting()
    camera.set_focus_mode(mode)
    wait_ms(camera, 1000)
    for _ in range(8):
        if camera.word(camera.symbols['ui_input_settings'] + DISP_MODE) == OWNER_DISP:
            break
        camera.press('back')
        wait_ms(camera, 500)
    wait_ms(camera, 1500)


def shoot(camera, half_ms, full_ms, after_ms):
    stage, panel = camera._shutter_stages(), Panel(camera)
    panel.sample()
    stage('half_press')
    panel.run(half_ms)
    if full_ms:
        stage('full_press')
        panel.run(full_ms)
    stage('released')
    panel.run(after_ms)
    return panel


def apply_setting(camera, name, value):
    from emulator.testbed.guest_calls import guest_call
    from tools.walkthroughs.target import stock_setting_ids
    guest_call(camera.board, camera.symbols['ui_apply_setting'],
               stock_setting_ids(camera.catalog.entry['id'])[name], value)
    wait_ms(camera, 1500)


def one_second(camera):
    """A one-second exposure, set with the body's own controls."""
    speed = camera.symbols['ui_input_settings'] + SHUTTER_SPEED
    if any(p['id'] == '1' for p in camera.physical_controls()['shutter_speed_dial']['positions']):
        camera.set_control_position('shutter_speed_dial', '1', lambda: camera.word(speed) == 28)
    else:
        camera.set_control_position('shutter_speed_dial', 'T', lambda: 13 <= camera.word(speed) <= 75)
        camera.return_to_shooting()
        for _ in range(63):
            if camera.word(speed) == 28:
                break
            camera.dial(1 if camera.word(speed) < 28 else -1)
    assert camera.word(speed) == 28, 'the shutter speed did not reach one second'
    wait_ms(camera, 1000)


def image_review(camera, value):
    from decomp.mods.focalized_ui.walkthroughs.image_display import IMAGE_DISP
    from tools.walkthroughs.navigation import select_value
    camera.select_menu_item(IMAGE_DISP)
    camera.open_menu_item(IMAGE_DISP)
    select_value(camera, value)
    camera.press('menu')
    camera.return_to_shooting()
    wait_ms(camera, 1500)


def record_state(camera):
    s = camera.symbols
    base = next(s[n] for n in ('record_transition_state', 'ui_dispatch_state') if n in s)
    return int.from_bytes(camera.board.read_memory(base + RECORD_STATE, 2, 0), 'little')


def shot_case(name, title, prepare, after_ms):
    @needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
    @walkthrough(title, role='test')
    def case(camera, guide):
        ready(camera)
        prepare(camera)
        panel = shoot(camera, 400, 200, after_ms)
        with guide.step(title):
            panel.check()
            assert record_state(camera) in (LIVE_VIEW, REVIEW), 'the shot did not finish'
    case.__name__ = name  # the guide's identity
    return case


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
@walkthrough('Focal keeps the shooting display through half-presses and shots', role='test')
def single_shots(camera, guide):
    ready(camera)
    for title, half, full, after in (('A half-press without a shot', 900, 0, 900),
                                     ('A shot', 400, 200, 2000),
                                     ('A quick shot', 8, 120, 2000)):
        panel = shoot(camera, half, full, after)
        with guide.step(title):
            panel.check()


self_timer_shot = shot_case('self_timer_shot', 'Focal keeps the shooting display through a self-timer shot',
                            lambda camera: apply_setting(camera, 'UI_SETP_SELFTIMER', 1), 5000)
long_exposure = shot_case('long_exposure', 'Focal keeps the shooting display through a one-second exposure',
                          one_second, 3500)
raw_and_jpeg = shot_case('raw_and_jpeg', 'Focal keeps the shooting display through a FINE+RAW shot',
                         lambda camera: apply_setting(camera, 'UI_SETP_QUALITY', 2), 3000)
review_off = shot_case('review_off', 'Focal keeps the shooting display with image review off',
                       lambda camera: image_review(camera, 5), 2500)
review_short = shot_case('review_short', 'Focal keeps the shooting display through a 1.5 second review',
                         lambda camera: image_review(camera, 3), 4000)
review_held = shot_case('review_held', 'Focal keeps the shooting display through a continuous review',
                        lambda camera: image_review(camera, 0), 3000)


def burst(name, index, title):
    @needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
    @walkthrough(title, role='test')
    def case(camera, guide):
        from tools.walkthroughs.drive import select_burst_drive
        rates = select_burst_drive(camera, guide)['rates']
        select_burst_drive(camera, guide, rate=rates[index])
        ready(camera)
        panel = shoot(camera, 800, 1200, 3000)
        with guide.step(title):
            panel.check()
            assert panel.texts, 'stock showed no storing message after the burst'
    case.__name__ = name  # the guide's identity
    return case


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
@walkthrough("The histogram's buffers go back for the capture", role='test')
def histogram_buffers(camera, guide):
    """A half-press keeps the histogram's window, whose two buffers come from
    the memory a capture's own work may need: they are free by the time the
    capture's blackout shows, and come back with live view."""
    from decomp.mods.focalized_ui.walkthroughs.half_press_display import _show_histogram
    held = lambda: camera.word(camera.symbols['Focalized_stockWindowBytes'])
    _show_histogram(camera)
    with guide.step('The histogram on the shooting display'):
        assert held(), 'the histogram has no window'
    stage = camera._shutter_stages()
    stage('half_press')
    wait_ms(camera, 400)
    stage('full_press')
    camera.wait_until(lambda: record_state(camera) == CAPTURE, 'the capture', seconds=3, track_frames=False)
    captured = camera.board.virtual_ticks
    camera.wait_until(lambda: not held(), "the histogram's buffers to go back", seconds=1, track_frames=False)
    released = round((camera.board.virtual_ticks - captured) * 1000 / TICKS_PER_SECOND, 1)
    stage('released')
    camera.wait_until(lambda: record_state(camera) == LIVE_VIEW, 'live view', seconds=6, track_frames=False)
    wait_ms(camera, 500)
    with guide.step('The histogram after the shot'):
        assert released <= RELEASED_MS, ('ms from the capture to the released buffers', released)
        assert held(), 'the histogram did not come back'


def turn_focus_selector(camera, mode):
    """Turn the selector and return at once: the display changes under the caller's samples."""
    camera.board.native.set_position('focus_mode_selector', {'afs': 'S', 'mf': 'M'}[mode])


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
@walkthrough('Stock takes the panel on a complete frame', role='test')
def undrawable_screen(camera, guide):
    """The X70's manual-focus distance scale is drawn by VGLIB itself, so its
    screens stay stock's, through a shot too. Turning the selector gives stock
    the display Focal had: the panel keeps Focal's last frame until stock has
    finished another. On a body where Focal draws manual focus it keeps the
    display."""
    from decomp.mods.focalized_ui.walkthroughs.half_press_display import _PanelDraws
    ready(camera)
    panel, blank, moved, times, updates = Panel(camera), [], [], [], []
    panel.sample()
    last, before = panel.source, int(panel.shown.sum())
    with _PanelDraws(camera) as draws, SceneUpdates(camera, updates):
        draws.press = 'manual focus'
        turn_focus_selector(camera, 'mf')
        for _ in range(300):
            advance(camera, SAMPLE_TICKS)
            panel.sample()
            shown = channels(camera)
            if LAYER_CHANNEL in shown:
                last = shown[LAYER_CHANNEL]
                continue
            source = shown.get(STOCK_CHANNEL)
            if not moved and source != last:
                blank.append((panel.ms(), 'the first buffer is not the one Focal showed', last, source))
            if not moved or moved[-1] != source:
                moved.append(source)
                times.append(camera.board.virtual_ticks)
                if source is None or int(panel._drawn(source).sum()) * 2 < before:
                    blank.append((panel.ms(), 'a blank or partial frame', source))
    fallback = bool(moved)
    with guide.step('Manual focus'):
        if not fallback:
            panel.check()
            return
        assert not blank, ('the panel lost its display as stock took it', blank)
        assert not draws.hits, ('stock drew into the buffer on the panel (when, buffer)', draws.hits)
        assert len(moved) > 1, 'stock never showed its own frame'
        # Focal's last frame stays for one of stock's updates at most, and no
        # longer than stock takes between two: the values under it may have
        # changed. A lost frame step held stock's frame back to 268 ms.
        held = round((times[1] - times[0]) * 1000 / TICKS_PER_SECOND, 1)
        waited = [at for at in updates if times[0] < at < times[1]]
        print('HANDOVER', held, len(waited), flush=True)
        assert len(waited) <= 1, ("stock's updates before its frame", len(waited))
        assert held <= HANDOVER_MS, ("ms Focal's last frame stayed", held)
        assert LAYER_CHANNEL not in channels(camera)
    turn_focus_selector(camera, 'afs')
    wait_ms(camera, 1500)
    panel = Panel(camera)
    panel.run(200)
    with guide.step('Single AF: Focal has the display again'):
        panel.check()


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim', 'halation_shots')
@walkthrough('Focal keeps the shooting display through a shot with a long still effect', role='test')
def still_effect(camera, guide):
    """HALATION ULTRA works on the still after the capture."""
    from tools.walkthroughs.framing.outcomes import apply_menu_choice
    apply_menu_choice(camera, guide, 'halation_strength_item', 4, 'ULTRA')
    ready(camera)
    done = camera.word(camera.symbols['halation_shots'])
    panel = shoot(camera, 400, 200, 6000)
    with guide.step('A shot with HALATION ULTRA'):
        assert camera.word(camera.symbols['halation_shots']) == done + 1, 'the effect did not run in the window'
        panel.check()
        assert record_state(camera) == LIVE_VIEW, 'the shot did not finish'


burst_low = burst('burst_low', 0, 'Focal keeps the shooting display through a CL burst')
burst_high = burst('burst_high', -1, 'Focal keeps the shooting display through a CH burst')


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
@walkthrough('Keeping the shooting display adds no shutter lag', role='test')
def shutter_lag(camera, guide):
    """Quick manual-focus shots: the full press comes while the half-press
    screen is being shown. The handover at the half-press held the capture
    back to 24 to 40 ms after the full press in five shots of six."""
    ready(camera, 'mf')
    lags, returns = [], []
    for shot in range(6):
        wait_ms(camera, 700 + 37 * shot)
        stage = camera._shutter_stages()
        stage('half_press')
        wait_ms(camera, 8)
        stage('full_press')
        pressed = camera.board.virtual_ticks
        camera.wait_until(lambda: record_state(camera) == CAPTURE, 'the capture', seconds=3, track_frames=False)
        captured = camera.board.virtual_ticks
        stage('released')
        camera.wait_until(lambda: record_state(camera) == LIVE_VIEW, 'live view', seconds=6, track_frames=False)
        lags.append(round((captured - pressed) * 1000 / TICKS_PER_SECOND, 1))
        returns.append(round((camera.board.virtual_ticks - captured) * 1000 / TICKS_PER_SECOND, 1))
    with guide.step('Six quick shots'):
        assert max(lags) <= LAG_MS, ('ms from the full press to the capture', lags)
        assert max(returns) <= RETURN_MS, ('ms from the capture to live view', returns)


class SceneUpdates(EntryProbe):
    """The ticks at which stock's display updates ended."""

    def __init__(self, camera, ends):
        self.camera, self.ends = camera, ends
        self.routine = camera.symbols['x70_compositor_stock_scene'] & ~1

    def _hit(self, cpu):
        from fujimod.emulator import registers
        if not cpu.reg_read(registers.R0):
            self.ends.append(self.camera.board.virtual_ticks)


class _Steps(EntryProbe):
    """When Focal's frame step ran: [start, finish] in ticks."""

    def __init__(self, camera, routine, spans):
        self.camera, self.routine, self.spans = camera, camera.symbols[routine] & ~1, spans
        self.starts = routine == 'FM_FocalStepPost_start'

    def _hit(self, cpu):
        now = self.camera.board.virtual_ticks
        if self.starts:
            self.spans.append([now, None])
        elif self.spans:
            self.spans[-1][1] = now


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
@walkthrough('A full press during a layout does not wait for the next one', role='test')
def shutter_lag_in_layout(camera, guide):
    """The full press lands at eight points of the frame step that lays out a
    held half-press's screen. The step gives its rest to the press: with the
    UI task asleep between two steps the capture came 19 to 37 ms after it."""
    ready(camera)
    ms = lambda ticks: round(ticks * 1000 / TICKS_PER_SECOND, 2)
    lags, inside = [], 0
    for point in range(8):
        wait_ms(camera, 700)
        spans, stage = [], camera._shutter_stages()
        with _Steps(camera, 'FM_FocalStepPost_start', spans), _Steps(camera, 'FM_FocalStepPost_finish', spans):
            stage('half_press')
            wait_ms(camera, 250)
            status = host_status_addresses(camera.symbols)
            camera.wait_until(lambda: camera.word(camera.symbols['step_post']) & 1 and
                              camera.word(status['requested']) != camera.word(status['laid_out']),
                              'a layout', seconds=4, track_frames=False)
            advance(camera, max(1, point * TICKS_PER_SECOND // 4000))
            pressed = camera.board.virtual_ticks
            stage('full_press')
            camera.wait_until(lambda: record_state(camera) == CAPTURE, 'the capture', seconds=3, track_frames=False)
            lags.append(ms(camera.board.virtual_ticks - pressed))
        inside += any(start <= pressed and (end is None or pressed < end) for start, end in spans)
        stage('released')
        camera.wait_until(lambda: record_state(camera) == LIVE_VIEW, 'live view', seconds=6, track_frames=False)
    print('LAG IN LAYOUT', lags, inside, flush=True)
    with guide.step('Eight full presses during a layout'):
        assert inside >= 4, ('the full presses missed the frame step', inside)
        assert max(lags) <= LAG_MS, ('ms from the full press to the capture', lags)


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim', 'x70_still_timing')
@walkthrough('A half-press during still processing keeps the shooting display', role='test')
def press_while_processing(camera, guide):
    """Long still effects run on the capture worker after the shot, with the
    storing display up. A second half-press comes in the middle of them:
    Focal keeps the display, and stock's UI task its turns."""
    from tools.walkthroughs.framing.outcomes import apply_menu_choice
    from tools.walkthroughs.ready_waits import ready_waits
    from tools.walkthroughs.still_chain import still_chain
    for item, index, label in PROCESSING_EFFECTS:
        apply_menu_choice(camera, guide, item, index, label)
    ready(camera)
    chain, stage, panel = still_chain(camera), camera._shutter_stages(), Panel(camera)
    active = camera.symbols['x70_still_passes_running']
    panel.sample()
    with ready_waits(camera, 'main_ui') as waits:
        stage('half_press')
        panel.run(400)
        stage('full_press')
        panel.run(200)
        stage('released')
        while not camera.word(active):
            panel.run(20)
            assert panel.ms() < 4000, 'the effects did not start'
        started = panel.ms()
        panel.run(300)
        during = bool(camera.word(active))
        stage = camera._shutter_stages()
        stage('half_press')
        panel.run(600)
        stage('released')
        panel.run(4000)
    shot = chain.shot()
    print('PROCESSING', shot, started, during, round(waits.longest_ms, 1), flush=True)
    with guide.step('A half-press while the effects run'):
        assert shot['ran'] and during, ('the half-press missed the effects', shot, started)
        panel.check()
        assert waits.longest_ms < UI_WAIT_MS, ("stock's UI task waited for the effects (ms)", waits.longest_ms)
        assert record_state(camera) == LIVE_VIEW, 'the shot did not finish'

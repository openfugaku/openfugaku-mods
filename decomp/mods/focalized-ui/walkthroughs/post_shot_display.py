"""The shooting display comes back once after a shot, whoever draws it.

Five manual-focus shots, each at another point of stock's display update and
with another half-press before the full press. Where Focal draws manual focus
it keeps the panel throughout (through_shot.py). Where stock does (the X70's
distance scale), stock's icons stay on up to the capture's blackout, stay off
through it, and come back once.

Before Focal kept the display, the half-press gave it to stock and the return
to live view took it back, which these shots caught three ways on the X-E2S:
the layer shown on a stock buffer it had not drawn (the icons off again for
about 70 ms), stock's icons shown for a frame before Focal's, and the icons
blinking before the blackout (owner reports, 2026-12-18). On the X70 the hold
that kept stock's OSD off for Focal's first frame also delayed stock's own
icons to 540 ms after the capture.
"""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.progress import TICKS_PER_SECOND

from decomp.mods.focalized_ui.walkthroughs.through_shot import (
    LAYER_CHANNEL, LIVE_VIEW, SAMPLE_TICKS, Panel, advance, channels, ready, record_state, wait_ms)

BEFORE_MS = (200, 330, 460, 590, 720)
# A quick press takes the capture's blackout within a frame or two of the
# half-press screen.
HALF_MS = (8, 30, 80, 300, 300)
FULL_MS, AFTER_MS = 200, 2000
# Stock's icons follow live view's return by about 310 ms on the X70.
BACK_MS = 400


def _icons(camera):
    """Lit pixels of the bottom row of icons on the LCD; 0 without graphics."""
    if not channels(camera):
        return 0
    frame = camera.board.scanout(camera.osd_memory.lcd_instance())
    if frame is None or frame.rgb is None:
        return 0
    return int((frame.rgb[frame.rgb.shape[0] * 5 // 6:].min(axis=2) > 180).sum())


class _StockIcons:
    """When stock's icons went off and came back through one shot."""

    def __init__(self, camera, lit):
        self.camera, self.lit, self.start = camera, lit, camera.board.virtual_ticks
        self.changes, self.live = [(0, True)], None

    def sample(self):
        ms = (self.camera.board.virtual_ticks - self.start) * 1000 // TICKS_PER_SECOND
        shown = _icons(self.camera) * 2 >= self.lit
        if shown != self.changes[-1][1]:
            self.changes.append((ms, shown))
        if len(self.changes) > 1 and self.live is None and record_state(self.camera) == LIVE_VIEW:
            self.live = ms

    def run(self, milliseconds):
        end = self.camera.board.virtual_ticks + milliseconds * TICKS_PER_SECOND // 1000
        while self.camera.board.virtual_ticks < end:
            advance(self.camera, SAMPLE_TICKS)
            self.sample()

    def check(self):
        assert [shown for _, shown in self.changes] == [True, False, True], (
            'the icons did not go off once and come back once (ms, shown)', self.changes)
        assert self.live is not None and self.changes[-1][0] - self.live <= BACK_MS, (
            'ms from live view to the icons', self.live, self.changes)


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
@walkthrough('The shooting display comes back once after a shot', role='test')
def icons_after_shot(camera, guide):
    ready(camera, 'mf')
    lit = _icons(camera)
    assert lit, 'the shooting display shows no icons before the shots'
    focal = LAYER_CHANNEL in channels(camera)
    stage = camera._shutter_stages()
    for shot, (before, half) in enumerate(zip(BEFORE_MS, HALF_MS)):
        wait_ms(camera, before)
        watch = Panel(camera) if focal else _StockIcons(camera, lit)
        stage('half_press')
        watch.run(half)
        stage('full_press')
        watch.run(FULL_MS)
        stage('released')
        watch.run(AFTER_MS)
        with guide.step(f'Shot {shot + 1}, {half} ms after the half-press'):
            watch.check()

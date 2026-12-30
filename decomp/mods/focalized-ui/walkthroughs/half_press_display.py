"""The histogram stays on screen across half-presses.

Focal keeps the shooting display through a half-press (through_shot.py), and
the histogram stays in its own window over it. The handover to stock that the
half-press made before gave these their rules, which hold wherever stock still
takes the panel: the panel goes back to stock on the buffer the layer showed
last, and stock's next display update keeps off that buffer. An update draws
while its buffer is on the panel, and the camera shows the drawing (X-E2S,
diag-2: the histogram blank in the frame stock redrew in place after the layer
closed). The emulator draws at once, so the check is on the buffer each update
draws into. Stock also redraws its image surfaces in place (the histogram:
cleared, then plotted) on its own task, while the layer uploads an image a row
at a time on its own: drawn from stock's surface, the layer's last frame before
a half-press held a partly plotted histogram (X-E2S, fix-4: lit 36 and 296 of
about 2300 pixels for 200 to 250 ms). The layer draws stock's images only from
the capture's copy.
"""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.progress import TICKS_PER_SECOND

from decomp.mods.focalized_ui.walkthroughs._osd_frame import capture_frame_pointer, copied_lists
from decomp.mods.focalized_ui.walkthroughs.through_shot import EntryProbe, advance
from emulator.viewer.probe_table import ProbeTable

IMAGE = 3              # FM_OSD_IMAGE: stock's histogram
LAYER_CHANNEL, STOCK_CHANNEL = 3, 0  # the layer's window and stock's OSD window
WINDOW_CHANNEL = 2     # the histogram's own window, just above the layer's
SAMPLE_TICKS = TICKS_PER_SECOND // 250
WATCH_TICKS = TICKS_PER_SECOND * 2 // 5
# The holds and pauses differ, so each release finds stock's update at a
# different point.
HOLDS_MS = (600, 730, 860, 990, 1120, 1250)
RELEASED_MS = (1300, 1170, 1040, 910, 1430, 1560)


def _histogram(camera):
    """Stock's histogram item in the captured shooting display, or None."""
    if not capture_frame_pointer(camera):
        return None
    return next((item for item in copied_lists(camera)['objects'] if item['type'] == IMAGE), None)


def _plot(camera, item):
    """Lit pixels inside the histogram's box on the LCD, away from its edges;
    0 when the LCD shows no graphics at all."""
    frame = camera.board.scanout(camera.osd_memory.lcd_instance())
    if frame is None or frame.rgb is None:
        return 0
    rgb = frame.rgb
    height, width = rgb.shape[:2]
    scale_x, scale_y = width / 720, height / 480
    inset = 4
    region = rgb[int((item['y'] + inset) * scale_y):int((item['y'] + item['height'] - inset) * scale_y),
                 int((item['x'] + inset) * scale_x):int((item['x'] + item['width'] - inset) * scale_x)]
    return int((region.max(axis=2) > 200).sum())


def _channels(camera):
    """{channel: source} of the LCD's enabled graphics windows."""
    instance = camera.board.scanout_state()['instances'][camera.osd_memory.lcd_instance() or 1]
    return {c['channel']: c['source'] for layer in instance['graphics'] for c in layer['channels']
            if c['enabled'] and c['configured']}


class _PanelDraws(EntryProbe):
    """Stock display updates that start drawing into the OSD buffer on the panel."""
    DIMENSIONS, ENTRY = 6, 16  # render_surface_dimensions: u16 width, height; u32 buffers[2]; allocation

    def __init__(self, camera):
        self.camera, self.hits, self.press = camera, [], None
        self.routine = camera.symbols['vglib_update_display_surfaces'] & ~1
        self.table = camera.symbols['render_surface_dimensions']
        self.current = camera.symbols['render_state'] + 0x160

    def _buffers(self, source):
        for index in range(self.DIMENSIONS):
            pair = (self.camera.word(self.table + self.ENTRY * index + 4),
                    self.camera.word(self.table + self.ENTRY * index + 8))
            masked = [b & 0x1fffffff for b in pair]
            if source & 0x1fffffff in masked:
                return masked
        return None

    def _hit(self, cpu):
        if self.press is None:
            return
        shown = _channels(self.camera)
        source = shown.get(STOCK_CHANNEL)
        if source is None or LAYER_CHANNEL in shown:
            return
        source = int(source, 0) if isinstance(source, str) else int(source)
        buffers = self._buffers(source)
        if buffers is None:
            return
        target = buffers[self.camera.board.read_memory(self.current, 1, 0)[0] ^ 1]
        if target == source & 0x1fffffff:
            self.hits.append((self.press, f'{source:#x}'))


class _StockSurfaces(EntryProbe):
    """Layer images whose pixels are a surface stock's image objects draw from."""
    BANKS, BANK_OBJECTS, LIST_BYTES = 20, 128, 8   # ov48b_object_lists: head, tail
    NEXT, TEXT, KIND, IMAGE_KIND = 0x00, 0x0c, 0x14, 2  # ov48b_resource_object

    def __init__(self, camera):
        self.camera, self.hits, self.images = camera, [], 0
        self.routine = camera.symbols['Focal_LayerGL_setImage'] & ~1
        self.lists = camera.symbols['ov48b_object_lists']

    def _surfaces(self):
        word, surfaces = self.camera.word, set()
        for bank in range(1, self.BANKS):
            item = word(self.lists + self.LIST_BYTES * bank)
            for _ in range(self.BANK_OBJECTS):
                if not item:
                    break
                if word(item + self.KIND) == self.IMAGE_KIND and word(item + self.TEXT):
                    surfaces.add(word(item + self.TEXT))
                item = word(item + self.NEXT)
        return surfaces

    def _hit(self, cpu):
        from fujimod.emulator import registers
        image = cpu.reg_read(registers.R1)
        pixels = self.camera.word(image) if image else 0
        if not pixels:
            return
        self.images += 1
        if pixels in self._surfaces():
            self.hits.append(f'{pixels:#x}')


class _TextureUploads(EntryProbe):
    """GL texture uploads (glTexSubImage2D): on EXR II each one waits for the GPU."""

    def __init__(self, camera):
        self.camera, self.count = camera, 0
        self.routine = camera.symbols['gles_tex_sub_image2d'] & ~1

    def _hit(self, cpu):
        self.count += 1


def _window(camera):
    """The histogram window's source, or None while it is off."""
    return _channels(camera).get(WINDOW_CHANNEL)


def _wait_ms(camera, milliseconds):
    advance(camera, milliseconds * TICKS_PER_SECOND // 1000)


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
@walkthrough('The histogram stays on screen through half-presses', role='test')
def histogram_half_press(camera, guide):
    camera.return_to_shooting()
    camera.set_focus_mode('afs')
    for _ in range(6):
        _wait_ms(camera, 500)
        if _histogram(camera):
            break
        camera.press('back')
    item = _histogram(camera)
    assert item, 'DISP/BACK never showed a shooting display with the histogram'
    _wait_ms(camera, 1000)
    with guide.step('Shooting display with the histogram'):
        lit = _plot(camera, item)
        assert lit, 'the histogram shows no plot before the half-presses'
    stage = camera._shutter_stages()
    gaps, handed = [], []
    draws, surfaces = _PanelDraws(camera), _StockSurfaces(camera)
    with draws, surfaces:
        for press, (hold, released) in enumerate(zip(HOLDS_MS, RELEASED_MS)):
            draws.press = press
            _press(camera, stage, item, lit, press, hold, released, gaps, handed)
    # The histogram shows in its own window while the layer covers stock, so the layer may draw no image.
    assert not surfaces.hits, ("the layer drew an image from a surface stock redraws in place "
                               "(pixels)", sorted(set(surfaces.hits)))
    assert not handed, ('the half-press took the panel from Focal (press, ms, windows)', handed)
    assert not draws.hits, ('a stock display update drew into the buffer on the panel (press, buffer)', draws.hits)
    assert not gaps, ('the histogram went blank after a half-press (press, ms, lit pixels of '
                      f'{lit})', gaps)
    with guide.step('The histogram after the half-presses'):
        assert _plot(camera, item) * 2 >= lit


def _press(camera, stage, item, lit, press, hold, released, gaps, handed):
    """One half-press: hold, watching the first WATCH_TICKS, then release."""
    stage('half_press')
    start = camera.board.virtual_ticks
    while camera.board.virtual_ticks - start < WATCH_TICKS:
        advance(camera, SAMPLE_TICKS)
        shown, ms = _plot(camera, item), (camera.board.virtual_ticks - start) * 1000 // TICKS_PER_SECOND
        if shown * 2 < lit:
            gaps.append((press, ms, shown))
        windows = _channels(camera)
        if LAYER_CHANNEL not in windows or WINDOW_CHANNEL not in windows:
            handed.append((press, ms, sorted(windows)))
    _wait_ms(camera, hold - WATCH_TICKS * 1000 // TICKS_PER_SECOND)
    stage('released')
    _wait_ms(camera, released)


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim')
@walkthrough("The histogram follows stock's", role='test')
def histogram_follows_stock(camera, guide):
    """Stock redraws its histogram on each display update (7.5 a second on the histogram's DISP mode), and the
    layer must show each new one: an image item whose pixels change is a new frame. Compared by its surface
    alone, the layer kept its first histogram until another item changed. Here stock draws a histogram with
    only its left half (bins 0-63), then only its right half, in turn; the LCD's box must follow both."""
    import struct
    camera.return_to_shooting()
    camera.set_focus_mode('afs')
    for _ in range(6):
        _wait_ms(camera, 500)
        if _histogram(camera):
            break
        camera.press('back')
    item = _histogram(camera)
    assert item, 'DISP/BACK never showed a shooting display with the histogram'
    control = camera.symbols['ov48u_histogram_control']
    draw = camera.symbols['overlay_draw_histogram'] & ~1
    shape = {'left': None}

    def on_draw(cpu):
        if shape['left'] is not None:
            bins = camera.word(camera.word(control) + 0x200)  # ov48u_histogram_control->bins
            camera.board.write_memory(bins, struct.pack('<128I', *[1000 if (i < 64) == shape['left'] else 0
                                                                   for i in range(128)]))

    def halves():
        rgb = camera.board.scanout(camera.osd_memory.lcd_instance()).rgb
        height, width = rgb.shape[:2]
        sx, sy = width / 720, height / 480
        region = rgb[int((item['y'] + 4) * sy):int((item['y'] + item['height'] - 4) * sy),
                     int((item['x'] + 4) * sx):int((item['x'] + item['width'] - 4) * sx)]
        lit = region.max(axis=2) > 200
        return int(lit[:, :lit.shape[1] // 2].sum()), int(lit[:, lit.shape[1] // 2:].sum())

    camera._probes.setdefault(draw, [])
    camera.__dict__.setdefault('_observation_probes', ProbeTable()).setdefault(draw, []).append(on_draw)
    if camera.board.instruction_observer is None:
        camera.board.instruction_observer = camera._breakpoint
    for core in (0, 1):
        camera.board.native.instruction_points(core, sorted(camera._probes))
    missed, windowless = [], []
    with _TextureUploads(camera) as uploads:
        for left in (True, False, True):
            shape['left'] = left
            _wait_ms(camera, 600)
            shown_left, shown_right = halves()
            with guide.step(f'Stock draws only the {"left" if left else "right"} half of its histogram'):
                if not (shown_left > 4 * shown_right if left else shown_right > 4 * shown_left):
                    missed.append(('left' if left else 'right', shown_left, shown_right))
                if _window(camera) is None:
                    windowless.append('left' if left else 'right')
    shape['left'] = None
    assert not missed, ("the LCD's histogram did not follow stock's (stock's half, lit left, lit right)", missed)
    assert not windowless, ('the histogram was not in its own window', windowless)
    assert not uploads.count, ('GL uploaded textures while the window showed the histogram', uploads.count)


def _show_histogram(camera):
    camera.return_to_shooting()
    camera.set_focus_mode('afs')
    for _ in range(6):
        _wait_ms(camera, 500)
        if _histogram(camera):
            break
        camera.press('back')
    item = _histogram(camera)
    assert item, 'DISP/BACK never showed a shooting display with the histogram'
    _wait_ms(camera, 500)
    return item


@needs_linked('x70_compositor_stock_render', 'Focalized_stockDisplayClaim', 'Focalized_settingChanged')
@walkthrough('The histogram window gives way to the menu, Q and banners', role='test')
def histogram_window_gives_way(camera, guide):
    """The histogram's window sits over everything Focal draws, so it shows only on the bare shooting display:
    the menu, Q and a banner take it away, and it comes back after each. With the histogram off, its window
    goes too."""
    from emulator.testbed.guest_calls import guest_call
    item = _show_histogram(camera)
    with guide.step('Shooting display: the histogram in its own window'):
        assert _window(camera) is not None, 'the histogram window is off on the shooting display'
        assert _plot(camera, item), 'the histogram window shows no plot'

    camera.press('menu', navigation=True, capture=False)
    camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board), 'FUJIMOD menu', seconds=10,
                      track_frames=False)
    _wait_ms(camera, 200)
    with guide.step('MENU: the window is off'):
        assert _window(camera) is None, 'the histogram window shows over the menu'
    camera.return_to_shooting()
    _wait_ms(camera, 500)
    with guide.step('Back on the shooting display: the window is back'):
        assert _window(camera) is not None, 'the histogram window did not come back after the menu'

    camera.press('q', capture=False)
    _wait_ms(camera, 700)
    with guide.step('Q: the window is off'):
        assert _window(camera) is None, 'the histogram window shows over Q'
    camera.return_to_shooting()
    _wait_ms(camera, 500)
    with guide.step('Back from Q: the window is back'):
        assert _window(camera) is not None, 'the histogram window did not come back after Q'

    guest_call(camera.board, camera.symbols['Focalized_settingChanged'], 0, 0)
    _wait_ms(camera, 200)
    with guide.step('A banner: the window is off'):
        assert _window(camera) is None, 'the histogram window shows over a banner'
    _wait_ms(camera, 2500)
    with guide.step('The banner gone: the window is back'):
        assert _window(camera) is not None, 'the histogram window did not come back after the banner'

    for _ in range(6):
        camera.press('back')
        _wait_ms(camera, 500)
        if not _histogram(camera):
            break
    with guide.step('DISP without the histogram: the window is off'):
        assert not _histogram(camera), 'every DISP mode showed the histogram'
        assert _window(camera) is None, 'the histogram window stayed without the histogram'
        assert not camera.word('Focalized_stockWindowBytes'), 'the histogram window kept its buffers'


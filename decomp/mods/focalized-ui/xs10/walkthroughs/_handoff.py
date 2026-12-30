"""X-S10 3.11: the LCD picture when a hand-over to stock's menu ends (focalized-ui/xt3_stock_handoff.c).

MENU/OK on a row stock runs closes the Focal page and types keys into stock's own menu under a black cover with a
loading ring. The cover is painted into stock's presents of the screen, and stock presents only when it draws: a
frame with the cover stays on the LCD until stock's next present, and once stock's list for the row is drawn there
is none (this emulator: the open CONNECTION MODE list is presented 0.4, 1.0, 1.4 and 1.8 s after the last typed
key and not again).

A camera kept the ring over the open CONNECTION MODE list until the next key (2026-12-23; DOWN then showed the
list). The ring was kept on by the clock for 300 ms after the last typed key, and the camera drew its list inside
that time. Guides that read only stock's menu state passed, and so did the picture in this emulator: its CPU runs
6 instructions a timer tick, several times slower against the clock than the camera's, so here stock's first
present of the list comes after the 300 ms and none of the four carries the ring.

`press_ok` reads the LCD picture after the hand-over. On a card that still keeps the ring on by the clock (the
time of the last key, `spinner_end_ms`) it first makes that clock cover stock's draw as on the camera: the time is
moved along with the clock for `HOLD_SECONDS`, so every present of the list falls inside it. Camera time is the
board's timer ticks (fujimod/catalog/soc/xp4/soc.json: 54 MHz)."""
import struct

from emulator.viewer.xs10_311 import focal_nav as nav

TIMER_HZ = 54_000_000
STEP = 1_000_000                        # instructions between two looks at the camera
RING_BOX = (320, 200, 400, 280)         # the ring: twelve 8 px dots 26 px from the middle of the 720 x 480 screen
WALK_SECONDS = 12                       # longer than any walk: 14 keys took 3.3 s here, 16 keys 7 s on a camera
HOLD_SECONDS = 3.0                      # past stock's last present of a list here, 1.8 s after the last key


def seconds(camera, since):
    return (camera.board.virtual_ticks - since) / TIMER_HZ


def until(camera, predicate, limit, description, each=None):
    """Run until predicate() holds; the camera seconds that took. TimeoutError after `limit`. `each()` runs
    after every STEP."""
    start = camera.board.virtual_ticks
    while not predicate():
        if seconds(camera, start) > limit:
            raise TimeoutError(f'{description}: not within {limit} s of camera time: {camera.state()}')
        camera._run(STEP)
        if each is not None:
            each()
    return seconds(camera, start)


def run(camera, duration, each=None):
    start = camera.board.virtual_ticks
    while seconds(camera, start) < duration:
        if each is not None:
            each()
        camera._run(STEP)


def let_go(camera, control='menu_ok_button'):
    """Open the contact at once. The adapter's release waits for a quiet screen, which a walk under its ring does
    not give, and these guides act while the walk runs."""
    camera._drive(camera._ids().row_for(control), False)
    camera._note_input(control, False)


KEYS = dict(back='DISP_B', menu_ok='EXE_M', up='8DIR_U', down='8DIR_D', left='8DIR_L', right='8DIR_R', play='K_PLAY',
            q='K_Q')


def _contact(camera, key):
    return next(row for row in camera._ids().rows if row.get('debug_key') == KEYS[key])


def drive(camera, key, pressed):
    camera._drive(_contact(camera, key), pressed)


def tap(camera, key, hold=0.08, each=None):
    """A short press that waits for nothing after it: the adapter's `press` waits for a quiet screen. The contact is held
    for `hold` seconds and until the camera's key scanner has seen it."""
    ids, contact = camera._ids(), _contact(camera, key)
    camera._drive(contact, True)
    start = camera.board.virtual_ticks
    until(camera, lambda: camera._scanner(contact) == ids.pressed, 1, f'{key} at the key scanner', each)
    run(camera, hold - seconds(camera, start), each)
    camera._drive(contact, False)


def leave_stock(camera):
    """DISP/BACK out of a row's screen until the shooting screen is back. The last one out of the screen brings the
    Focal page (xt3_stock_handoff.c, the way back), which is closed then."""
    for _ in range(6):
        run(camera, 0.2)
        until(camera, lambda: not active(camera), 5, 'the way back to the Focal page')
        if nav.page_open(camera):
            nav.close_page(camera)
        if not camera.menu_open():
            break
        camera.press('back', until=False, description='BACK')
    camera.wait_until(lambda: not camera.menu_open() and not nav.page_open(camera), 'the shooting screen')
    assert camera.focal_health().error == 0, camera.focal_health()


def on_the_row(camera, key, description, limit=3):
    """`key` in a row's screen of stock's, which leads out of it: the Focal page is back, on the row (its caption and
    value are returned)."""
    row = camera.__dict__['_handed_row']
    camera.press(key, until=False, description=description)
    until(camera, lambda: nav.page_open(camera) and nav.state(camera).window_count, limit, f'the Focal page after {description}')
    run(camera, 1)
    assert nav.focused(camera)[0] == row and not camera.menu_open(), (row, nav.focused(camera), camera.state())
    return nav.focused(camera)


OPEN_REQUEST = 1 << 30                  # in stock's first UI request word: a bit no request of its own had here


def stop_in_stock(camera, list_open):
    """MENU/OK on a Focal row stock runs, and DISP/BACK while the walk is in stock's list with the row (`list_open()`): the
    walk stops there, in the camera's own menu. This is how a guide gets into that menu: DISP/BACK out of the row's screen
    leads back to the Focal page.

    Stock drops a key while a request of its UI task is open. One is forced here from the moment the list is open, so
    DISP/BACK stops the walk and does not close the list."""
    def request(is_open):
        word = camera.word(UI_REQUESTS) & ~OPEN_REQUEST
        camera.board.write_memory(UI_REQUESTS, struct.pack('<I', word | (OPEN_REQUEST if is_open else 0)))

    camera.set_input('menu_ok_button', 'pressed', edge=True)
    until(camera, lambda: not nav.page_open(camera), 2, 'the Focal page to close for the hand-over')
    let_go(camera)
    until(camera, list_open, WALK_SECONDS, "stock's list with the row")
    request(True)
    tap(camera, 'back')
    until(camera, lambda: not active(camera), 5, 'the hand-over to stop')
    request(False)
    stock_draws(camera, 1.5)
    assert list_open() and not nav.page_open(camera) and not cover_up(camera), camera.state()


def _symbol(camera, name):
    """The address of one of the hand-over's own variables in the card's link, None where it has none."""
    found = camera.__dict__.setdefault('_handoff_symbols', {})
    if name not in found:
        try:
            found[name] = nav.local_symbol(camera, name)
        except KeyError:
            found[name] = None
    return found[name]


def active(camera):
    return camera.word(_symbol(camera, 'handoff_active'))


def ring_passes(camera):
    """The screen passes that drew a foreground painter so far (lib/menu/screen-overlays' count). With the Focal
    page shut the loading ring is the only one."""
    return camera.word(camera.mod_address('x70_screen_overlay_passes') + 4)


def cover_up(camera):
    """The picture on the LCD (the newest frame scanned out) is the hand-over's cover: black everywhere outside
    the ring's box. Every fourth pixel of every fourth row is read."""
    frame = camera._frame
    width, height, rgba = frame['width'], frame['height'], bytes(frame['rgba'])
    for y in range(0, height, 4):
        inside = RING_BOX[1] <= y < RING_BOX[3]
        for x in range(0, width, 4):
            if inside and RING_BOX[0] <= x < RING_BOX[2]:
                continue
            at = 4 * (y * width + x)
            if max(rgba[at:at + 3]) > 24:
                return False
    return True


def picture(camera):
    """The newest frame scanned out, as bytes. Its number (`camera.frame_sequence()`) is no sign of a running live view:
    it rises only when the image differs from the last one, and the emulated scene stands still. Change the scene and see
    the LCD follow (`ways_out.live_view`)."""
    return bytes(camera._frame['rgba'])


def stock_draws(camera, duration):
    """Let stock draw its screen for `duration` seconds. On a card that keeps the ring on by the clock, the
    clock covers all of that time (module text)."""
    clock = _symbol(camera, 'spinner_end_ms')
    last_key, start = (camera.word(clock) if clock is not None else None), camera.board.virtual_ticks

    def held():                             # the time of the last key follows the clock, a millisecond count
        moved = last_key + int(seconds(camera, start) * 1000)
        camera.board.write_memory(clock, struct.pack('<I', moved & 0xffffffff))

    run(camera, duration, held if clock is not None else None)
    if clock is not None:
        run(camera, 0.5)                    # the clock's 300 ms run out


UI_REQUESTS = 0x01c1afb0                # stock's UI request words (two): a set bit is a request not answered yet
REC_SETPARAM = 1 << 12                  # the first word's bit of rec_setparam


class LateAnswers:
    """Stock's UI requests are answered late: from the moment `begins()` holds, every request bit stock sets is kept
    set until `late` seconds after it, then cleared. Call it after every step of the walk (press_ok's `each`).
    `held` is the bits kept, and stays 0 when stock made no request in that time.

    Stock's menu drops a key while a request is outstanding. Opening the menu makes one (rec_setparam, bit 12 of
    the first word), answered here in about 80 ms; a camera took longer and dropped the key the hand-over typed
    200 ms after the menu opened (X-S10 3.11, 2026-12-23). How long the camera takes is not known: the time is
    forced."""

    def __init__(self, camera, late, begins):
        self.camera, self.late, self.begins = camera, late, begins
        self.began, self.held, self.done = None, [0, 0], False

    def __call__(self):
        camera = self.camera
        if self.done or (self.began is None and not self.begins()):
            return
        if self.began is None:
            self.began = camera.board.virtual_ticks
        over = seconds(camera, self.began) >= self.late
        for index in range(2):
            now = camera.word(UI_REQUESTS + 4 * index)
            self.held[index] |= 0 if over else now
            wanted = now & ~self.held[index] if over else now | self.held[index]
            if wanted != now:
                camera.board.write_memory(UI_REQUESTS + 4 * index, struct.pack('<I', wanted))
        self.done = over


class RequestBeforeKey:
    """Stock makes a request of its UI task after the hand-over chose its first key and before that key is typed, and
    has the answer `answered` seconds later. Forced: a camera did it in three of four hand-overs, within 8 ms of the
    Focal page's close and answered inside 100 ms, and dropped the key (X-S10 3.11, 2026-12-26); here none is made
    in that time. Use it as press_ok's `before_release` (`ask`: the typed key waits while MENU/OK is down) and `each`."""

    def __init__(self, camera, answered):
        self.camera, self.answered, self.asked = camera, answered, None

    def ask(self):
        camera = self.camera
        until(camera, lambda: camera.word(_symbol(camera, 'key_head')) != camera.word(_symbol(camera, 'key_tail')), 1,
              'the first key of the hand-over')
        assert not camera.word(UI_REQUESTS), hex(camera.word(UI_REQUESTS))
        camera.board.write_memory(UI_REQUESTS, struct.pack('<I', REC_SETPARAM))
        self.asked = camera.board.virtual_ticks

    def __call__(self):
        camera = self.camera
        if self.asked is None or seconds(camera, self.asked) < self.answered:
            return
        camera.board.write_memory(UI_REQUESTS, struct.pack('<I', camera.word(UI_REQUESTS) & ~REC_SETPARAM))
        self.asked = None


def press_ok(camera, opened, description, each=None, before_release=None):
    """MENU/OK on a Focal row stock runs. Returns the camera seconds until `opened()` (stock's own screen for the
    row is up). Then stock draws that screen, and the LCD must show it: the hand-over is over, the picture is not
    the cover, and no screen pass since the row's screen opened drew the ring. `each()` runs after every step of
    the walk (LateAnswers), `before_release()` once, the page closed and MENU/OK still down (RequestBeforeKey)."""
    coverage = getattr(camera, 'menu_coverage', None) if getattr(camera, 'guide', None) is not None else None
    place = coverage.observe() if coverage is not None else None
    camera.__dict__['_handed_row'] = nav.focused(camera)[0]
    camera.set_input('menu_ok_button', 'pressed', edge=True)
    until(camera, lambda: not nav.page_open(camera), 2, 'the Focal page to close for the hand-over')
    if before_release is not None:
        before_release()
    let_go(camera)
    if place is not None:
        coverage.record(place, camera.input_index)
    took = until(camera, opened, WALK_SECONDS, description, each)
    ring = ring_passes(camera)
    stock_draws(camera, HOLD_SECONDS)
    assert opened() and not active(camera), camera.state()
    assert not cover_up(camera), f"the hand-over ended and the loading ring's cover is still on the LCD ({description})"
    assert ring_passes(camera) == ring, f'{ring_passes(camera) - ring} screen passes drew the ring after {description}'
    return took

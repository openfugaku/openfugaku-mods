"""X-S10 3.11: MENU as the first key after a start, before the page was prepared out of sight.

Focalized UI lays its menu and Q out once with the display hidden, so that they open at once later. That preparation
used to begin 1.5 s after a start, in the middle of stock's own start, and kept the core that stock's shooting task
needs: on the camera (2026-12-26) 33 of the task's 48 messages were waiting. It now begins when stock's start is over.
A MENU pressed before that has nothing prepared: the page must open by itself, with every icon and glyph.

The pictures are the check: the page of that first key and the page opened again after the preparation are the same.

MENU works even earlier, before stock has set its font up, half a second before the first picture. A page opened then
got every letter refused and kept the empty places: a menu without letters until the next start (camera, 2026-12-27)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xe4_201.controls import RELEASED_ADC
from emulator.viewer.xs10_311 import focal_nav as nav

TIMER_HZ = 54_000_000                   # fujimod/catalog/soc/xp4/soc.json
STATE, START_MS, END_MS, STOCK_TURN_MS = 0, 4, 8, 20   # Focalized_xt3WarmRecord (xt3_root.c)
IDLE, DONE = 0, 3
EARLIEST_MS = 4000                      # FOCAL_XP4_WARM_MIN_UPTIME_MS
PAGE = 0, 0, 720, 480
# The preparation takes about 2 s, 1.3 G instructions with its waits; a wait's own limit without this is 1 G.
PREPARED = dict(seconds=20, instruction_limit=6_000_000_000)
SHOOTING_POOL = 0x5d7d0 + 4 * 6         # message_block_pools: the pool of mailbox 7, stock's shooting task
AVAILABLE, LEFT_FREE = 8, 10            # its count of free blocks, and what this guide leaves of the 48
START_STEP = 1_000_000                  # instructions between two looks while the camera starts, about 3 ms


def _warm(camera, field):
    return camera.word(camera.mod_address('Focalized_xt3WarmRecord') + field)


def _icons_missing(camera):
    return camera.word(camera.mod_address('Focalized_xt3IconFailure'))


def _still(camera):
    """The page's picture once it holds still for half a second."""
    last, since = None, camera.board.virtual_ticks
    end = since + 20 * TIMER_HZ
    while camera.board.virtual_ticks < end:
        camera._run(20_000_000)
        picture = bytes(value for pixel in camera.pixels(PAGE) for value in pixel)
        if picture != last:
            last, since = picture, camera.board.virtual_ticks
        elif camera.board.virtual_ticks - since >= TIMER_HZ // 2:
            return picture
    raise TimeoutError('the page does not hold still')


@walkthrough('MENU as the first key after a start opens the whole Focal menu on the X-S10', role='test')
def before_the_preparation(camera, guide):
    assert (_warm(camera, STATE), _warm(camera, START_MS)) == (IDLE, 0), (
        'the hidden preparation began before stock\'s start was over',
        [_warm(camera, field) for field in (STATE, START_MS, END_MS)], camera.board.virtual_ticks / TIMER_HZ)
    with guide.step('MENU before anything was prepared'):
        nav.open_page(camera)
        first = _still(camera)
    assert not _warm(camera, START_MS) and not _icons_missing(camera)
    nav.close_page(camera)
    camera.wait_until(lambda: _warm(camera, STATE) == DONE, 'the hidden preparation to end', **PREPARED)
    assert _warm(camera, START_MS) >= EARLIEST_MS
    with guide.step('MENU after the preparation'):
        nav.open_page(camera)
        second = _still(camera)
    assert first == second, f'{sum(a != b for a, b in zip(first, second))} bytes of the page differ'
    assert not _icons_missing(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough("The Focal menu's hidden preparation waits for a busy shooting part, and still ends, on the X-S10",
             role='test')
def behind_with_messages(camera, guide):
    """The blocks are taken by lowering stock's own count of free ones. The preparation must wait for them, for half a
    second in all, and finish without them."""
    count = camera.word(SHOOTING_POOL) + AVAILABLE
    camera.wait_until(lambda: _warm(camera, STATE) not in (IDLE, DONE), 'the hidden preparation to begin', **PREPARED)
    taken = camera.word(count) - LEFT_FREE
    assert taken > 30, 'the shooting part is behind by itself'
    camera.board.write_memory(count, LEFT_FREE.to_bytes(4, 'little'))
    with guide.step('The preparation while the shooting part is behind'):
        camera.wait_until(lambda: _warm(camera, STATE) == DONE, 'the hidden preparation to end', **PREPARED)
    camera.board.write_memory(count, (camera.word(count) + taken).to_bytes(4, 'little'))
    waited = _warm(camera, STOCK_TURN_MS)
    assert 500 <= waited < 550, f'{waited} ms waited'
    assert not _icons_missing(camera)
    with guide.step('MENU after it'):
        nav.open_page(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('MENU while the camera still starts, before its font is there: the Focal menu gets all its letters on the '
             'X-S10', role='test')
def before_the_font(camera, guide):
    with guide.step('MENU on the running camera'):
        nav.open_page(camera)
        whole = _still(camera)
    nav.close_page(camera)
    channel, down = camera._pressed_sample(camera._ids().row_for('menu_ok_button')['scanner']['witness'])
    font = camera.mod_address('focal_font_active_handle')
    at_open = []

    def held_while_starting():
        """MENU goes down as soon as the menu listens, and is held until the page opens."""
        def run_until(seen, what):
            end = camera.board.virtual_ticks + 5 * TIMER_HZ
            while not seen():
                assert camera.board.virtual_ticks < end, f'{what} did not happen'
                camera._run(START_STEP)
        run_until(lambda: camera.word(camera.mod_address('Focalized_xt3RootProbe')), 'the start of the menu')
        camera.board.set_adc_input(channel, down)
        run_until(lambda: nav.page_open(camera), 'the page to open')
        at_open.append(camera.word(font))
        camera.board.set_adc_input(channel, RELEASED_ADC)

    with guide.step('MENU held while the camera starts'):
        camera.restart_with_sd_card(starting=held_while_starting, description='Cold start with MENU/OK held')
        assert at_open == [0], f'the page opened after the camera had set its font up: {at_open}'
        early = _still(camera)
    refused = camera.word(camera.mod_address('FM_FocalRenderer_glyphsRefused'))
    assert not refused, f'{refused} letters of the menu were refused and stay empty'
    assert early == whole, f'{sum(a != b for a, b in zip(early, whole))} bytes of the page differ'
    nav.close_page(camera)
    assert camera.focal_health().error == 0

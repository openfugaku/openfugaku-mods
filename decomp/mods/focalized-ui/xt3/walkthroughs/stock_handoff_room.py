"""X-T3 5.11: how much of its 20 s the longest hand-over to stock's menu takes (xt3_stock_handoff.c).

SET UP > USER SETTING > MY MENU SETTING > ADD ITEMS is the longest walk of the X-T3's menu: 16 keys from a stock menu
that opens on I.Q., through the UI mode change on entering SET UP. The X-T3's target does not name the words in which
stock keeps its outstanding UI requests (FOCAL_XP4_STOCK_UI_REQUESTS is 0), so the hand-over cannot wait for them, and
a key stock drops is typed again after 40 reads of its menu, 100 ms apart. The guide asks for room for one such key.

Measured 2026-12-24: 4.3 s for 16 keys, about 0.2 s a key and 1.2 s for the one that enters SET UP. One dropped key
makes that about 8.4 s, two about 12.5 s (computed, no key was dropped in the run).

Camera time is the board's timer ticks (fujimod/catalog/soc/xp4/soc.json: 54 MHz): the emulator's time, not a
camera's."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.adc_ladder import AdcLadder
from emulator.viewer.xt3_511 import focal_nav as nav

TIMER_HZ = 54_000_000
STEP = 1_000_000                # instructions between two looks at the camera
LIMIT_SECONDS = 20.0            # XT3_HANDOFF_WHOLE_MS
DROPPED_KEY_SECONDS = 4.1       # XT3_HANDOFF_SETTLE_READS reads, XT3_HANDOFF_SETTLE_MS apart, and the key itself


def _tap(camera, ladder, control, happened):
    """Press an ADC button until `happened()`, then let it go. The fixed hold of `camera.press` can move the focus two
    rows, and then never lands on every other row."""
    (channel, level), = ladder.presses(control, camera.catalog.data['inputs']['bindings']).items()
    camera.board.set_adc_input(channel, level)
    started = camera.board.virtual_ticks
    while not happened():
        assert (camera.board.virtual_ticks - started) / TIMER_HZ < 5, (control, camera.state())
        camera._run(STEP)
    camera.board.set_adc_input(channel, ladder.baseline()[channel])
    camera.settle(60_000_000)


def _to_row(camera, ladder, label):
    """The focus on the row `label` of the list shown, from the list's first row down."""
    passed = []
    while nav.focused(camera)[0] != label:
        row = nav.state(camera).row
        passed.append((row, nav.focused(camera)[0]))
        assert len(passed) <= nav.state(camera).rows, (label, passed)
        _tap(camera, ladder, 'down', lambda: nav.state(camera).row != row)


@walkthrough('The longest hand-over to stock\'s menu on the X-T3 leaves time for a dropped key', role='test')
def longest_walk(camera, guide):
    ladder = AdcLadder(camera._adc)
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_titles(camera).index('SET UP'))
    for label in ('USER SETTING', 'MY MENU SETTING', 'ADD ITEMS'):
        _to_row(camera, ladder, label)
        if label != 'ADD ITEMS':
            depth = nav.state(camera).depth
            _tap(camera, ladder, 'menu_ok', lambda: nav.state(camera).depth == depth + 1)
    active, last = (nav.local_symbol(camera, name) for name in ('handoff_active', 'handoff_last'))
    seconds = lambda since: (camera.board.virtual_ticks - since) / TIMER_HZ

    # MENU/OK let go when the page has closed: `press` waits for a quiet screen, which the walk's loading ring does not
    # give.
    injected = camera.injected_keys()
    (channel, level), = ladder.presses('menu_ok', camera.catalog.data['inputs']['bindings']).items()
    camera.board.set_adc_input(channel, level)
    started = camera.board.virtual_ticks
    while not camera.word(active):
        assert seconds(started) < 2, camera.state()
        camera._run(STEP)
    camera.board.set_adc_input(channel, ladder.baseline()[channel])
    started, typed = camera.board.virtual_ticks, []     # typed: when stock got each key's press
    while camera.word(active):
        assert seconds(started) < LIMIT_SECONDS + 1, (camera.state(), typed)
        if (camera.injected_keys() - injected + 1) // 2 > len(typed):
            typed.append(round(seconds(started), 2))
        camera._run(STEP)
    took = seconds(started)
    with guide.step(f"MENU/OK on ADD ITEMS: stock's screen after {len(typed)} keys and {took:.1f} s",
                    'keys at ' + ', '.join(f'{at:.2f}' for at in typed) + ' s'):
        assert camera.word(last) and camera.menu_open() and not nav.page_open(camera), camera.state()
    assert took + DROPPED_KEY_SECONDS < LIMIT_SECONDS, (took, typed)

"""FOCUS BKT SETTING on the X-T20: the rows of stock's BKT SETTING page, each value applied and saved."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.settings_save import wait_loaded
from tools.walkthroughs.value_items import every_value

# focus_bkt.c: the saved key, the variable and the value choice 0 stands for. The default is not written.
ROWS = dict(mode=('MODE', 'FM_focusBkt_mode', 0, 0), frames=('FRAMES', 'FM_focusBkt_frames', 1, 10),
            step=('STEP', 'FM_focusBkt_step', 1, 5), interval=('INTERVAL', 'FM_focusBkt_interval', 0, 0))


def _choose(camera, guide, row, values, label=str, limit=20):
    name, symbol, first, default = ROWS[row]
    every_value(camera, guide, f'focus_bkt_{row}_item', name,
                [(value - first, label(value)) for value in values],
                applied=lambda index: camera.word(symbol) == index + first,
                section='focus_bkt',
                saved=lambda document, index: document.get(row, default) == index + first, limit=limit)


@walkthrough('Choose every FOCUS BKT MODE and INTERVAL')
def mode_and_interval(camera, guide):
    camera.set_focus_mode('mf')
    wait_loaded(camera)
    _choose(camera, guide, 'mode', (1, 0), label=('MANUAL', 'AUTO').__getitem__)
    _choose(camera, guide, 'interval', (*range(1, 11), 0), label='{}s'.format)


@walkthrough('Choose every FOCUS BKT STEP')
def steps(camera, guide):
    camera.set_focus_mode('mf')
    wait_loaded(camera)
    _choose(camera, guide, 'step', (1, 2, 3, 4, 6, 7, 8, 9, 10, 5))


@walkthrough('Choose FOCUS BKT FRAMES from 1 to 100')
def frames(camera, guide):
    camera.set_focus_mode('mf')
    wait_loaded(camera)
    # Both ends and every digit count.
    _choose(camera, guide, 'frames', (9, 3, 2, 1, 10, 99, 100), limit=100)

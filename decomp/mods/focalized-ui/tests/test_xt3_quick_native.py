"""X-T3 5.11 emulator coverage for the Focalized Q grid (T12d): Q over REC opens FocalUI's view-only
Q page instead of the stock Q menu.

One cold boot of a production SD card with the focalized-ui mod. Q takes the stock Q over (the key
filter consumes it), the 16 tiles are the stock layout the quick model reads, the d-pad moves the
focused tile, the rear dial changes its value, OK opens its values, BACK closes the page, and MENU still opens the root. Frames are saved under
out/xt3_quick/ (or $XT3_QUICK_OUT).
"""
import os
import struct
import tempfile
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]
OUT = Path(os.environ.get('XT3_QUICK_OUT', ROOT / 'out' / 'xt3_quick'))
ROOT_FIELDS = ('registered opens closes active error key_events last_key last_phase steps '
               'gl_state show_tries open_result shown').split()
LABEL, TILES = 48, 16
REDRAW_QUIET = 300_000_000
Q_GROUND_RGB = (34, 34, 34)  # the stock Q look's ground (STOCK_Q_GROUND in xt3_quick_screen.c)

pytestmark = [pytest.mark.slow, pytest.mark.focalized_ui_cpu_seconds(3000),
              pytest.mark.timeout(3000)]

TITLES = ['SELECT', 'AF MODE', 'DYNAMIC RANGE', 'WHITE BALANCE', 'NOISE REDUCTION',
          'IMAGE SIZE', 'IMAGE QUALITY', 'FILM SIMULATION', 'HIGHLIGHT TONE', 'SHADOW TONE',
          'COLOR', 'SHARPNESS', 'SELF-TIMER', 'FACE/EYE DETECTION SETTING',
          'FLASH FUNCTION SETTING', 'LCD BRIGHTNESS']
ENUMERATED = set(range(TILES))


def text(raw):
    return raw.split(b'\0', 1)[0].decode('utf-8')


def root_probe(camera):
    data = camera.read(camera.mod_address('Focalized_xt3RootProbe'), 4 * len(ROOT_FIELDS))
    return dict(zip(ROOT_FIELDS, struct.unpack(f'<{len(ROOT_FIELDS)}I', data)))


def quick_state(camera):
    size = 28 + LABEL * (1 + 2 * TILES)
    data = camera.read(camera.mod_address('Focalized_xt3QuickState'), size)
    focus, tiles, mask, prop, value, applied, refused = struct.unpack_from('<7I', data)
    at = 28
    title = text(data[at:at + LABEL])
    at += LABEL
    titles = [text(data[at + i * LABEL:at + (i + 1) * LABEL]) for i in range(TILES)]
    at += TILES * LABEL
    values = [text(data[at + i * LABEL:at + (i + 1) * LABEL]) for i in range(TILES)]
    return dict(property=prop, value=value, applied=applied, refused=refused, focus=focus, tiles=tiles, mask=mask, title=title, titles=titles, values=values)


def values_open(camera):
    """Whether the focused tile's value list is up (Focalized_Xt3QuickAssignState: open, values)."""
    state = struct.unpack('<7I', camera.read(camera.mod_address('Focalized_xt3QuickAssignState'), 28))
    return bool(state[0] and state[6])


def boot(mod_names):
    """A cold boot to REC of a production SD card with `mod_names`."""
    from emulator.viewer.camera_catalog import CameraCatalog
    from emulator.viewer.xt3_511.card import CardBuild
    from tools.sd_boot import xp4_mods
    OUT.mkdir(parents=True, exist_ok=True)
    work = tempfile.mkdtemp(prefix='xt3-quick-', dir=OUT)
    mods, card = Path(work) / 'mods', Path(work) / 'card'
    xp4_mods.request_build('xt3-511', mod_names, mods)
    xp4_mods.compose_sd_card('xt3-511', mods, card, packing='packed', variant='production', sd_card_read='rom')
    catalog = CameraCatalog.load('xt3-511')
    inventory = CardBuild.load(card, mods, firmware_id=catalog.data['firmware_id'],
                               firmware_sha256=catalog.data['firmware_sha256'])
    return catalog.implementation('camera')(inventory, Path(work) / 'run', catalog=catalog)


@pytest.fixture(scope='module')
def camera():
    return boot(['fujimod', 'focalized-ui'])


def shot(camera, name):
    camera.settle(REDRAW_QUIET)
    camera.capture().save(str(OUT / name))


def test_xt3_quick_grid(camera):
    probe = root_probe(camera)
    assert probe['registered'] == 1 and probe['error'] == 0, probe
    assert camera.menu_open() == 0 and camera.mode() == 3, camera.state()

    # Q over REC opens the Focal Q page; the stock Q never opens under it.
    camera.press('quick', until=lambda: root_probe(camera)['shown'] == 1, description='the Q page to show')
    probe = root_probe(camera)
    assert probe['opens'] == 1 and probe['active'] == 1 and probe['error'] == 0, probe
    assert camera.menu_open() == 0 and camera.mode() == 3, camera.state()
    camera.wait_until(lambda: camera.pixels((400, 4, 401, 5))[0] == Q_GROUND_RGB, 'the Q page')
    state = quick_state(camera)
    assert state['tiles'] == TILES and state['focus'] == 0, state
    assert state['titles'] == TITLES, state['titles']
    assert state['title'] == TITLES[0], state
    assert {i for i in range(TILES) if state['mask'] >> i & 1} == ENUMERATED, state
    assert state['values'][3] == 'AUTO' and state['values'][6] == 'FINE', state['values']
    shot(camera, 'q_grid.png')
    # Waiting past the stock 1.5 s hold timer leaves the page open and stock Q closed.
    camera.settle(3_000_000_000)
    assert root_probe(camera)['active'] == 1 and camera.menu_open() == 0, camera.state()

    # The d-pad moves the focused tile: RIGHT, DOWN, LEFT, UP.
    for key, focus in (('right', 1), ('down', 5), ('left', 4), ('up', 0)):
        camera.press(key, until=lambda focus=focus: quick_state(camera)['focus'] == focus,
                     description=f'focus {focus}')
        state = quick_state(camera)
        assert state['title'] == TITLES[focus], state
        shot(camera, f'q_focus_{focus}.png')

    # The rear dial steps the focused tile's stock value; each change persists across closing Q.
    def goto(slot):
        # The focus is kept across closing Q, so move by the grid delta (4 columns, no wrap needed).
        while quick_state(camera)['focus'] != slot:
            now = quick_state(camera)['focus']
            if now // 4 != slot // 4:
                key = 'down' if now // 4 < slot // 4 else 'up'
            else:
                key = 'right' if now % 4 < slot % 4 else 'left'
            camera.press(key, until=lambda now=now: quick_state(camera)['focus'] != now,
                         description=f'focus toward {slot}')

    def step(slot, before, direction):
        base = quick_state(camera)['applied']
        camera.turn_dial('rear_command_dial', direction, until=lambda: quick_state(camera)['applied'] == base + 1,
                         description=f'tile {slot} to change')
        camera.settle(REDRAW_QUIET)
        state = quick_state(camera)
        assert state['refused'] == 0 and state['values'][slot] != before, state
        return state

    def reopen():
        camera.press('back', until=lambda: root_probe(camera)['active'] == 0, description='Q to close')
        camera.press('quick', until=lambda: root_probe(camera)['active'] == 1, description='Q to reopen')
        camera.wait_until(lambda: quick_state(camera)['tiles'] == TILES, 'the tiles')

    # The last value is the stock key the tile starts with when the test knows it (brightness 7).
    for slot, name, stock in ((6, 'quality', None), (3, 'wb', None), (15, 'brightness', 7)):
        goto(slot)
        before = quick_state(camera)
        original, value0 = before['values'][slot], before['value'] if stock is None else stock
        state = step(slot, original, 1)
        changed, value1 = state['values'][slot], state['value']
        assert state['property'] and value1 != value0, state
        shot(camera, f'q_{name}_changed.png')
        reopen()
        again = quick_state(camera)
        assert again['values'][slot] == changed, again['values']
        shot(camera, f'q_{name}_persisted.png')
        goto(slot)
        # The opposite tick restores the original value.
        step(slot, changed, -1)
        assert quick_state(camera)['values'][slot] == original
        assert quick_state(camera)['value'] == value0
        shot(camera, f'q_{name}_restored.png')

    # BACK closes the page.
    camera.press('back', until=lambda: root_probe(camera)['active'] == 0, description='the Q page to close')
    probe = root_probe(camera)
    assert probe['closes'] == 4 and probe['error'] == 0, probe
    camera.wait_until(lambda: camera.pixels((400, 4, 401, 5))[0] != Q_GROUND_RGB, 'the stock view to return')
    assert camera.menu_open() == 0 and camera.mode() == 3, camera.state()
    shot(camera, 'q_closed.png')

    # Q opens it again and Q closes it.
    camera.press('quick', until=lambda: root_probe(camera)['active'] == 1, description='the Q page to reopen')
    camera.press('quick', until=lambda: root_probe(camera)['active'] == 0, description='Q to close the page')
    assert root_probe(camera)['closes'] == 5

    # OK opens the focused tile's values, as a tap does; BACK leaves them, then the page.
    camera.press('quick', until=lambda: root_probe(camera)['active'] == 1, description='the Q page to reopen')
    camera.press('menu_ok', until=lambda: values_open(camera), description="OK to open the tile's values")
    shot(camera, 'q_values.png')
    camera.press('back', until=lambda: not values_open(camera), description='the values to close')
    assert root_probe(camera)['active'] == 1, root_probe(camera)
    camera.press('back', until=lambda: root_probe(camera)['active'] == 0, description='BACK to close the page')
    assert root_probe(camera)['closes'] == 6 and root_probe(camera)['error'] == 0

    # The root still opens on MENU.
    camera.press('menu_ok', until=lambda: root_probe(camera)['active'] == 1, description='the root page')
    assert camera.menu_open() == 0, camera.state()
    shot(camera, 'menu_root.png')
    camera.press('back', until=lambda: root_probe(camera)['active'] == 0, description='the root to close')
    assert root_probe(camera)['error'] == 0

"""X-T4 2.12: SET UP > DEVTOOLS in the Focal menu: BUILD OVERLAY and OVERLAY RENDERING, every value through the keypad."""
from io import BytesIO
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav
from tools.walkthroughs.build_overlay import ASSETS

SET_UP = 'SET UP'
# Live view: lib/menu/screen-overlays draws the identity into PIC0, FujiMod's own Y,Cb,Cr picture layer
# (xt4-212/own_layer.c), not into stock's A,B,G,R surface, so its white scans out as 224 grey (emulated X-T4 2.12,
# 2026-12-15: all 880 ink points of the brand at 224, none at 255).
LIVE_WHITE = 224
CACHE_COPY, CACHE_OFF = 1, 2  # enum x70_screen_cache_mode (lib/screen-cache): COMPOSITOR 0, COPY 1, OFF 2


def _devtools(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, SET_UP))
    nav.enter_group(camera, 'DEVTOOLS')


def _set_build_overlay(camera, choice):
    _devtools(camera)
    nav.set_row(camera, 'BUILD OVERLAY', choice)
    nav.leave_group(camera)
    nav.close_page(camera)


def _live_brand(camera):
    """The share of the brand's opaque ink (fujimod/assets/brand.png at the linked fujimod_live_brand_at)
    that the newest rear-screen frame shows in PIC0's white (LIVE_WHITE), as the X70 guide measures the live identity."""
    import numpy as np
    from PIL import Image
    pixels = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'))
    # The X-T4 rear screen is 900x600, not the X-T3's 720x480.
    assert pixels.shape == (600, 900, 3), pixels.shape
    height, width = pixels.shape[:2]
    brand = np.asarray(Image.open(ASSETS / 'brand.png').convert('RGBA'))
    rows, columns = np.nonzero(brand[:, :, 3] > 250)
    x, y = struct.unpack('<2h', camera.read(camera.mod_address('fujimod_live_brand_at'), 4))
    assert rows.size and 0 <= y and y + rows.max() < height and 0 <= x and x + columns.max() < width, (x, y)
    observed = pixels[rows + y, columns + x].astype(int)
    return float((np.abs(observed - LIVE_WHITE).max(axis=1) < 5).mean()), (x, y), int(rows.size)


def _assert_live_brand(camera, guide, enabled):
    with guide.step('View the shooting display with BUILD OVERLAY ' + ('ON' if enabled else 'OFF')):
        assert not nav.page_open(camera) and camera.menu_open() == 0, camera.state()
        assert nav.mod_int(camera, 'build_overlay_enabled') == enabled
        fraction, at, points = _live_brand(camera)
        if enabled:
            assert fraction > .98, ('The live build identity is incomplete', fraction, at)
        else:
            assert fraction < .2, ('The live build identity remains after OFF', fraction, at)
    guide.report.setdefault('build_identity_pixels', []).append(dict(
        enabled=bool(enabled), live=True, at=list(at), opaque_ink_points=points, matching_fraction=fraction))


@walkthrough('Choose BUILD OVERLAY on the X-T4', role='test')
def build_overlay(camera, guide):
    _devtools(camera)
    choices = nav.walk_picker(camera, guide, 'BUILD OVERLAY', lambda: nav.mod_int(camera, 'build_overlay_enabled'),
                              {'OFF': 0, 'ON': 1})
    assert sorted(choices) == ['OFF', 'ON'], choices
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0
    # The setting's effect on screen: the shooting display draws the build identity only while it is ON.
    original = nav.mod_int(camera, 'build_overlay_enabled')
    _assert_live_brand(camera, guide, original)
    _set_build_overlay(camera, 'OFF' if original else 'ON')
    _assert_live_brand(camera, guide, 1 - original)
    _set_build_overlay(camera, 'ON' if original else 'OFF')
    _assert_live_brand(camera, guide, original)
    assert camera.focal_health().error == 0


@walkthrough('Choose OVERLAY RENDERING on the X-T4', role='test')
def overlay_rendering(camera, guide):
    _devtools(camera)
    choices = nav.walk_picker(camera, guide, 'OVERLAY RENDERING', lambda: nav.mod_int(camera, 'x70_screen_cache_mode'),
                              {'COMPOSITOR': 0, 'COPY': CACHE_COPY, 'OFF': CACHE_OFF})
    assert {'COPY', 'OFF'} <= set(choices), choices
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Open DEVTOOLS on the X-T4', role='test')
def dev_tools_page(camera, guide):
    """SET UP > DEVTOOLS, the lib-dev-tools page that holds the rows above: opening it covers the page's own menu
    surface (the Focal page published the list it shows, and RAM resolves it to the dev_tools_item table)."""
    _devtools(camera)
    with guide.step('Open SET UP > DEVTOOLS'):
        rows = nav.row_labels(camera)
        # usb-debug and bug-report add their rows only on a card that links them.
        assert [row for row in rows if row not in ('USB DEBUGGING', 'BUG REPORT SHORTCUT')] == [
            'BUILD OVERLAY', 'OVERLAY RENDERING'], rows
    opened = [event for event in guide.report['interactions'] if event['item'] == 'lib-dev-tools/dev_tools_item']
    assert opened, 'opening DEVTOOLS recorded no coverage of lib-dev-tools/dev_tools_item'
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0

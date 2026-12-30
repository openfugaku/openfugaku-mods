"""X-T3 5.11: SET UP > DEVTOOLS in the Focal menu: BUILD OVERLAY and OVERLAY RENDERING, every value through the keypad."""
from io import BytesIO
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.walkthroughs.build_overlay import ASSETS

SET_UP = 5
CACHE_COPY, CACHE_OFF = 1, 2  # enum x70_screen_cache_mode (lib/screen-cache): COMPOSITOR 0, COPY 1, OFF 2


def _devtools(camera):
    nav.open_page(camera)
    nav.rail_to(camera, SET_UP)
    nav.enter_group(camera, 'DEVTOOLS')


def _set_build_overlay(camera, choice):
    _devtools(camera)
    nav.set_row(camera, 'BUILD OVERLAY', choice)
    nav.leave_group(camera)
    nav.close_page(camera)


def _live_brand(camera):
    """The share of the brand's opaque ink (fujimod/assets/brand.png at the linked fujimod_live_brand_at)
    that the newest rear-screen frame shows in white, as the X70 guide measures the live identity."""
    import numpy as np
    from PIL import Image
    pixels = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'))
    assert pixels.shape == (480, 720, 3), pixels.shape
    brand = np.asarray(Image.open(ASSETS / 'brand.png').convert('RGBA'))
    rows, columns = np.nonzero(brand[:, :, 3] > 250)
    x, y = struct.unpack('<2h', camera.read(camera.mod_address('fujimod_live_brand_at'), 4))
    assert rows.size and 0 <= y and y + rows.max() < 480 and 0 <= x and x + columns.max() < 720, (x, y)
    observed = pixels[rows + y, columns + x].astype(int)
    return float((np.abs(observed - 255).max(axis=1) < 5).mean()), (x, y), int(rows.size)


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


@walkthrough('Choose BUILD OVERLAY on the X-T3', role='test')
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


@walkthrough('Choose OVERLAY RENDERING on the X-T3', role='test')
def overlay_rendering(camera, guide):
    _devtools(camera)
    choices = nav.walk_picker(camera, guide, 'OVERLAY RENDERING', lambda: nav.mod_int(camera, 'x70_screen_cache_mode'),
                              {'COMPOSITOR': 0, 'COPY': CACHE_COPY, 'OFF': CACHE_OFF})
    assert {'COPY', 'OFF'} <= set(choices), choices
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0

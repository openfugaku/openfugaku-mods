"""X-T4 2.12: SET UP > DEVTOOLS > BUILD OVERLAY. ON shows the FujiMod identity over live view, and OFF, the default,
does not. Chosen with the keys in the menu look the camera opens in; the state is read from RAM and the identity from
the scanned-out LCD frame."""
from io import BytesIO
import struct

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from tools.walkthroughs.build_overlay import ASSETS
from tools.walkthroughs.fixtures import card_files

OFF, ON = 0, 1
# lib/menu/screen-overlays draws the identity into a picture layer of FujiMod's own (xt4-212/own_layer.c), whose white
# scans out as this grey.
LIVE_WHITE = 224


def _live_brand(camera):
    """The share of the brand's opaque ink (fujimod/assets/brand.png at `fujimod_live_brand_at`) that the rear screen
    shows in the layer's white."""
    import numpy as np
    from PIL import Image
    pixels = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'))
    brand = np.asarray(Image.open(ASSETS / 'brand.png').convert('RGBA'))
    rows, columns = np.nonzero(brand[:, :, 3] > 250)
    x, y = struct.unpack('<2h', camera.read(camera.mod_address('fujimod_live_brand_at'), 4))
    height, width = pixels.shape[:2]
    assert rows.size and 0 <= y and y + rows.max() < height and 0 <= x and x + columns.max() < width, (x, y)
    observed = pixels[rows + y, columns + x].astype(int)
    return float((np.abs(observed - LIVE_WHITE).max(axis=1) < 5).mean())


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Choose BUILD OVERLAY on the X-T4', role='test')
def build_overlay(camera, guide):
    # The guide ends with the overlay ON: while it is drawn, the emulated X-T4 drops most navigation keys.
    assert camera.mod_value('build_overlay_enabled') == OFF
    with guide.step('Live view shows no FujiMod identity'):
        assert _live_brand(camera) < .2, _live_brand(camera)
    with guide.step('Choose SET UP > DEVTOOLS'):
        nav.open_menu(camera)
        nav.rail_to(camera, 'SET UP', 'up')
        nav.find_label(camera, 'DEVTOOLS', 'up')
    nav.open_focused(camera, 'DEVTOOLS')
    nav.find_label(camera, 'BUILD OVERLAY')
    assert nav.text(nav.observed(camera).focused_value) == 'OFF', nav.text(nav.observed(camera).focused_value)
    with guide.step('Choose BUILD OVERLAY > ON'):
        nav.toggle(camera, 'BUILD OVERLAY')
    assert camera.mod_value('build_overlay_enabled') == ON
    assert nav.text(nav.observed(camera).focused_value) == 'ON', nav.text(nav.observed(camera).focused_value)
    nav.close_menu(camera)
    with guide.step('Live view shows the FujiMod identity'):
        assert _live_brand(camera) > .98, _live_brand(camera)
    assert camera.focal_health().error == 0

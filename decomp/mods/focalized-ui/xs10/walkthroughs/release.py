"""X-S10 3.11: SET UP > FUJIMOD SET-UP, the release's smoke guide of the page (tools/walkthroughs/release-smoke.json).

This body draws the STOCK look's page (xt3_fujimod_rows.c), which has no MODS list. HIDE FEATURES is the page that names
the image's mods: every feature the image registers (lib/features) has a row there. `menu/hide_features` chooses every
value of every row; this guide opens the pages and compares the rows."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

menu = import_module('decomp.mods.focalized-ui.xs10.walkthroughs.menu')


@walkthrough('Open FUJIMOD SET-UP and list its features on the X-S10', role='test')
def fujimod_set_up(camera, guide):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, menu.SET_UP))
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    rows = nav.row_labels(camera)
    boot_setup = ['BOOT SETUP'] if 'sd-autostart' in camera.inventory.components else []
    assert rows == ['MENU STYLE', *boot_setup, 'HIDE FEATURES'], rows
    with guide.step('Choose SET UP > FUJIMOD SET-UP'):
        pass
    nav.enter_group(camera, 'HIDE FEATURES')
    keys, hidden = menu._hidden_features(camera)
    features = nav.row_labels(camera)
    assert features and len(set(features)) == len(features) == len(keys) and not hidden, (features, keys, hidden)
    with guide.step(f'Choose HIDE FEATURES: all {len(features)} features'):
        pass
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0

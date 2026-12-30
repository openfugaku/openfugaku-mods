"""X-T4 2.12: SHOOTING MENU > HIGH ISO NR. After stock's nine values the list ends with the mod's LUMA NR OFF and
COLOR NR LOW (keys 10 and 11). Each is chosen with the keys, held by the mod (`nr_xp4_enabled`, `nr_xp4_value`) and is
the option the list opens on again; stock's value is then restored and the mod lets go."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import tree_nav as nav
from tools.walkthroughs.fixtures import card_files

ROW = 'HIGH ISO NR'
STOCK_CHOICES = 9
EXTRAS = {'LUMA NR OFF': 10, 'COLOR NR LOW': 11}


def _extra(camera):
    """The mod's extra key in effect, or 0 while a stock value is."""
    return camera.mod_value('nr_xp4_value') if camera.mod_value('nr_xp4_enabled') else 0


@card_files(nav.DEFAULT_LOOK)
@walkthrough('Choose the added HIGH ISO NR values on the X-T4', role='test')
def added_values(camera, guide):
    assert _extra(camera) == 0
    with guide.step(f'Choose SHOOTING MENU > {ROW}'):
        nav.open_menu(camera)
        # The row ends IMAGE PROCESSING: it is nearer upwards from the next tab's section.
        nav.next_tab(camera)
        nav.to_rows(camera)
        nav.find_label(camera, ROW, 'up')
    opened = nav.open_picker(camera, ROW)
    original = opened.option_index
    assert opened.option_count == STOCK_CHOICES + len(EXTRAS) and original < STOCK_CHOICES, (
        opened.option_count, original)
    for index, (label, key) in enumerate(EXTRAS.items(), STOCK_CHOICES):
        nav.to_option(camera, index)
        assert nav.text(nav.observed(camera).option_label) == label, nav.text(nav.observed(camera).option_label)
        with guide.step(f'Choose {ROW} > {label}'):
            nav.apply_option(camera, index, label)
        assert _extra(camera) == key, (label, _extra(camera))
        assert nav.open_picker(camera, ROW).option_index == index, (label, nav.observed(camera).option_index)
    with guide.step(f'Choose {ROW} > the stock value'):
        nav.apply_option(camera, original, ROW)
    assert _extra(camera) == 0, _extra(camera)
    nav.close_menu(camera)
    assert camera.focal_health().error == 0

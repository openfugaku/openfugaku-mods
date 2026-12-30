"""X-T3 5.11: IMAGE QUALITY SETTING > NOISE REDUCTION in the Focal menu. The picker lists the stock -4..+4 values and
the mod's LUMA NR OFF and COLOR NR LOW (keys 10 and 11); each is applied through the keypad and read back from the
mod's own state (nr_xp4_enabled, nr_xp4_value). The same extras are offered on a CUSTOM SETTING slot page."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav

STOCK_CHOICES = 9
EXTRAS = ('LUMA NR OFF', 'COLOR NR LOW')


def _extra(camera):
    """0 while a stock value is current, else the mod's extra key (10 LUMA NR OFF, 11 COLOR NR LOW)."""
    return nav.mod_int(camera, 'nr_xp4_value') if nav.mod_int(camera, 'nr_xp4_enabled') else 0


@walkthrough('Choose NOISE REDUCTION on the X-T3', role='test')
def noise_reduction_row(camera, guide):
    nav.open_page(camera)
    choices = nav.walk_picker(camera, guide, 'NOISE REDUCTION', lambda: _extra(camera),
                              lambda index: index + 1 if index >= STOCK_CHOICES else 0)
    assert len(choices) == STOCK_CHOICES + 2 and tuple(choices[STOCK_CHOICES:]) == EXTRAS, choices
    nav.close_page(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose NOISE REDUCTION extras on a CUSTOM SETTING slot page on the X-T3', role='test')
def noise_reduction_custom_setting(camera, guide):
    nav.open_page(camera)
    nav.choose_label(camera, 'NOISE REDUCTION', EXTRAS[0])
    nav.enter_custom_page(camera, 0)
    assert 'NOISE REDUCTION' in nav.row_labels(camera), nav.window(camera)
    choices = nav.walk_picker(camera, guide, 'NOISE REDUCTION', lambda: _extra(camera),
                              lambda index: index + 1 if index >= STOCK_CHOICES else 0)
    assert len(choices) == STOCK_CHOICES + 2 and tuple(choices[STOCK_CHOICES:]) == EXTRAS, choices
    # The slot keeps its own value and the camera keeps its own, whichever way the page is left.
    for save, kept in ((True, EXTRAS[1]), (False, EXTRAS[1])):
        nav.choose_label(camera, 'NOISE REDUCTION', EXTRAS[1] if save else '0')
        nav.leave_custom_page(camera, save=save)
        assert _extra(camera) == 10, ('the custom setting changed the camera', save, _extra(camera))
        nav.leave_group(camera)
        assert nav.row_values(camera, ['NOISE REDUCTION']) == {'NOISE REDUCTION': EXTRAS[0]}
        nav.enter_custom_page(camera, 0)
        assert nav.row_values(camera, ['NOISE REDUCTION']) == {'NOISE REDUCTION': kept}, save
    nav.goto_index(camera, 0)
    assert nav.focused(camera)[0] == 'SAVE CURRENT SETTINGS', nav.focused(camera)
    depth = nav.state(camera).depth
    camera.press('menu_ok', until=lambda: nav.state(camera).depth == depth - 1 and not nav.state(camera).picker,
                 description='the list of custom settings after saving the current settings in CUSTOM 1')
    assert _extra(camera) == 10, ('saving the current settings changed the camera', _extra(camera))
    nav.leave_group(camera)
    nav.choose_label(camera, 'NOISE REDUCTION', '0')
    nav.enter_custom_page(camera, 0)
    assert nav.row_values(camera, ['NOISE REDUCTION']) == {'NOISE REDUCTION': EXTRAS[0]}
    nav.choose_label(camera, 'NOISE REDUCTION', '0')
    nav.leave_custom_page(camera, save=True)
    nav.leave_group(camera)
    nav.close_page(camera)
    assert camera.focal_health().error == 0

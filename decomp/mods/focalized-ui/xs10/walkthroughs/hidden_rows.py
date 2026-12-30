"""X-S10 3.11: a feature hidden in SET UP > FUJIMOD SET-UP > HIDE FEATURES takes its row out of the menu.

SMOOTH SKIN EFFECT's row is hidden with the smooth-skin feature. The guide ends with it shown."""

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

FEATURE = 'SMOOTH SKIN EFFECT'


def _set(camera, choice):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'SET UP'))
    nav.enter_group(camera, 'FUJIMOD SET-UP')
    nav.enter_group(camera, 'HIDE FEATURES')
    nav.choose_label(camera, FEATURE, choice)
    while nav.state(camera).depth:
        nav.leave_group(camera)
    nav.close_page(camera)


def _image_quality(camera):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))


@walkthrough('A hidden feature has no row in IMAGE QUALITY SETTING on the X-S10', role='test')
def hidden_rows(camera, guide):
    _image_quality(camera)
    shown = nav.row_labels(camera)
    assert shown.count(FEATURE) == 1, shown
    nav.close_page(camera)
    _set(camera, 'HIDE')
    _image_quality(camera)
    rows = nav.row_labels(camera)
    with guide.step(f'IMAGE QUALITY SETTING while {FEATURE} is hidden'):
        pass
    assert rows == [label for label in shown if label != FEATURE], (rows, shown)
    nav.close_page(camera)
    _set(camera, 'SHOW')
    _image_quality(camera)
    nav.goto_row(camera, FEATURE)
    assert nav.state(camera).rows == len(shown), (nav.state(camera).rows, shown)
    nav.close_page(camera)
    assert camera.focal_health().error == 0

"""X-S10 3.11: the three CUSTOM SETTINGS BKT rows of SHOOTING SETTING.

lib/menu places them after the stock FILM SIMULATION BKT row (xpp/shooting_rows.c): CUSTOM SETTINGS BKT (OFF / ON),
CUSTOM BKT FRAME 2 and CUSTOM BKT FRAME 3 (---, C1..C4). The guide checks that place, chooses every option on the
Focal page and reads it back from the mod's state, and checks that FUJIMOD/SETTINGS.JSN keeps the choices and a start
with the same card brings them back. capture.py takes the photos."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_built

from .xs10_rows import CHOICE, FRAME2, FRAME3, OPTIONS, SHOOTING, choose, close, held, nav, open_tab, saved

STOCK_ROW = 'FILM SIMULATION BKT'
KEPT = {CHOICE: 1, FRAME2: 1, FRAME3: 4}


@needs_built('focalized-ui')
@walkthrough('Choose the CUSTOM SETTINGS BKT rows on the X-S10', role='test')
def rows(camera, guide):
    assert [held(camera, label) for label in OPTIONS] == [0, 0, 0], 'the rows start at OFF, ---, ---'
    open_tab(camera, SHOOTING)
    nav.goto_row(camera, STOCK_ROW)
    first = nav.state(camera).row
    for offset, (label, options) in enumerate(OPTIONS.items(), 1):
        nav.goto_row(camera, label)
        assert nav.state(camera).row == first + offset, (label, first, nav.state(camera).row)
        labels = nav.walk_picker(camera, guide, label, lambda label=label: held(camera, label))
        assert tuple(labels) == options, labels
    close(camera)
    choose(camera, guide, KEPT)
    with guide.step('SETTINGS.JSN keeps the choices'):
        camera.wait_until(lambda: saved(camera) == (True, 1, 4), 'the custom_settings_bkt section', seconds=30)
    with guide.step('Switch the camera off and on: the rows keep their choices'):
        camera.restart_with_sd_card()
        camera.wait_until(lambda: [held(camera, label) for label in KEPT] == list(KEPT.values()),
                          'the saved choices to load', seconds=30)

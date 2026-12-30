"""X-S10 3.11: SHOOTING SETTING > INTERVAL PRIORITY MODE on the Focal page.

The build places the row in the stock SHOOTING SETTING list after INTERVAL TIMER SHOOTING EXPOSURE SMOOTHING
(interval_timer.c interval_priority_last). The guide checks that place, the live value after
each choice, and that the choice reaches FUJIMOD/SETTINGS.JSN section "interval_timer" ({"priority": "on"}; {} for
OFF, the X100VI default).

The guide starts no interval run, so it does not show what the choice does to an exposure."""

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.applicability import needs_built

from .xs10_shooting_setting import PRIORITY, SMOOTHING, nav, open_shooting_setting

VALUE = 'FM_intervalTimer_priority'
CHOICES = {'ON': 1, 'OFF': 0}           # caption: FM_intervalTimer_priority, in the row's order (interval_timer.c)
# lib/xpp-settings saves on its 300 ms poll once REC is idle with the menu closed; the walkthrough's render
# limit (one emulated second) is too short for the card write.
SAVE_WAIT = 4_000_000_000


def saved_priority(camera):
    """interval_timer.priority as SETTINGS.JSN holds it: OFF encodes as {}, which leaves no section, so a document
    without one reads 'off'. None before the first save or while a save is in progress."""
    from fujimod._native.emulator import NativeError
    try:
        section = saved_settings.section(camera, 'interval_timer', {})
    except NativeError as error:
        if str(error) == 'Card path not found':   # before the first save
            return None
        raise
    return None if section is None else section.get('priority', 'off')


def choose_priority(camera, guide, nav):
    """The guide's steps with a body's navigation; the X-T4 runs them too."""
    assert camera.mod_value(VALUE) == CHOICES['OFF']
    open_shooting_setting(camera, nav)
    nav.goto_row(camera, SMOOTHING)
    row = nav.state(camera).row
    nav.goto_row(camera, PRIORITY)
    assert nav.state(camera).row == row + 1, (row, nav.state(camera).row)
    labels = nav.walk_picker(camera, guide, PRIORITY, lambda: camera.mod_value(VALUE), CHOICES)
    assert labels == list(CHOICES), labels
    nav.close_page(camera)
    for label, saved in (('ON', 'on'), ('OFF', 'off')):
        open_shooting_setting(camera, nav)
        nav.open_picker(camera, PRIORITY)
        with guide.step(f'Choose {PRIORITY} > {label}'):
            nav.apply_choice(camera, list(CHOICES).index(label))
        nav.wait_row_shows(camera, PRIORITY, label)
        nav.close_page(camera)
        with guide.step(f'{saved_settings.SETTINGS} interval_timer.priority is {saved}'):
            camera.wait_until(lambda: saved_priority(camera) == saved, f'interval_timer.priority = {saved}',
                              instruction_limit=SAVE_WAIT)
    assert camera.focal_health().error == 0


@needs_built('focalized-ui')
@walkthrough('Choose INTERVAL PRIORITY MODE on the X-S10', role='test')
def priority_row(camera, guide):
    choose_priority(camera, guide, nav)

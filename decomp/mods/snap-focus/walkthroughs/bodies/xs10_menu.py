"""X-S10 3.11: choose the MF SNAP FOCUS distance on the Focal page's IMAGE QUALITY SETTING tab.

snap-focus/menu.c declares the MF SNAP FOCUS row; lib/menu-shooting's XP4 layer places it after the stock rows of
the I.Q. page, which the Focal page draws from the same table. The guide walks it with keypad presses through the
shared published-state navigation (`emulator.viewer.xs10_311.focal_nav`) and checks the settings after each choice:
- a distance enables SNAP FOCUS and saves its millimetres as the target (menu.c, lib/focus/camera/preset-scale);
- OFF disables SNAP FOCUS and keeps the saved distance;
- DISP/BACK in the chooser keeps the distance saved before it opened.
The guide chooses OFF and every distance the row lists, 0.3 m to INF, ends on the card's default, 1 m, then highlights
INF and leaves with DISP/BACK. The page stays open from the first choice to the last: opening it again for each choice
walks the whole tab again. It does not move the lens: a choice only saves the distance.
"""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xs10_311 import focal_nav as nav

ITEM = 'snap_focus_distance_item'
IMAGE_QUALITY = 'IMAGE QUALITY SETTING'
ROW = 'MF SNAP FOCUS'
INFINITY = 65535                 # lib/focus fm_focus_scale_units.h FM_FOCUS_SCALE_INFINITY: the saved target of INF
MODE_DIAL = 'M'                  # the emulator runs the live view several times slower at the boot position, AUTO
# (caption, picker index, snap_enabled, snap_target), with OFF's target None: OFF keeps the saved distance. OFF is
# chosen right after 0.3 m, the choice next to it, so it keeps 300 also where the picker previews what it passes.
CHOICES = (('0.3m', 1, 1, 300), ('OFF', 0, 0, None), ('1.5m', 3, 1, 1500), ('2m', 4, 1, 2000), ('2.5m', 5, 1, 2500),
           ('3.5m', 6, 1, 3500), ('5m', 7, 1, 5000), ('INF', 8, 1, INFINITY), ('1m', 2, 1, 1000))


def _saved(camera):
    return camera.mod_value('snap_enabled'), camera.mod_value('snap_target')


def _open(camera, nav):
    nav.open_page(camera)
    nav.rail_to(camera, nav.tab_index(camera, IMAGE_QUALITY))


def _highlight(camera, nav, label, index):
    nav.open_picker(camera, ROW)
    nav.move_choice(camera, index)
    assert nav.choice_label(camera) == label, (label, nav.choice_label(camera))


def choose_distances(camera, guide, nav):
    """The guide's steps with a body's navigation; the X-T4 runs them too."""
    assert _saved(camera) == (1, 1000), _saved(camera)
    _open(camera, nav)
    listed = nav.open_picker(camera, ROW).choices
    assert sorted(index for _, index, *_ in CHOICES) == list(range(listed)), listed
    camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
    for label, index, enabled, target in CHOICES:
        before = _saved(camera)[1]
        with guide.step(f'Choose {IMAGE_QUALITY} > {ROW} > {label}'):
            _highlight(camera, nav, label, index)
            nav.apply_choice(camera, index)

        def verify(camera, guide, label=label, enabled=enabled, target=target, before=before):
            nav.wait_row_shows(camera, ROW, label)
            with guide.step(f'MF SNAP FOCUS is {label}'):
                assert _saved(camera) == (enabled, before if target is None else target), (label, _saved(camera))
                assert camera.mod_value('snap_hyperfocal') == 0
        camera.verify_option(ITEM, index, verify)

    with guide.step('Highlight INF'):
        _highlight(camera, nav, 'INF', 8)
    with guide.step('DISP/BACK keeps 1m'):
        camera.press('back', until=lambda: nav.state(camera).picker == 0, description='the picker to close')
        assert _saved(camera) == (1, 1000), _saved(camera)
    nav.close_page(camera)
    assert _saved(camera) == (1, 1000), _saved(camera)
    assert camera.focal_health().error == 0


@walkthrough('Choose the MF SNAP FOCUS distance on the X-S10', role='test')
def distance_row(camera, guide):
    if camera.control_position('mode_dial') != MODE_DIAL:
        with guide.step('Turn the mode dial to M'):
            camera.set_mode_dial(MODE_DIAL)
    choose_distances(camera, guide, nav)

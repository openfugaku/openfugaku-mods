"""The parts of the release's Snap focus flow (tools/walkthroughs/release-heroes.json) on an X-Processor 4 body whose
Focal page lists stock's menu: each MF SNAP FOCUS distance chosen with the keys and saved by the mod. The guides carry
the shared parts' names (../distance.py). `off` also reads the whole list, which has no HYPERFOCAL: the mod declares it
last and lists it only where the lens code can move there (FM_FocusPreset_hasHyperfocal)."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.walkthroughs.heroes import observe_options

ROW, ITEM = 'MF SNAP FOCUS', 'snap-focus/snap_focus_distance_item'
INFINITY = 65535                # lib/focus fm_focus_scale_units.h FM_FOCUS_SCALE_INFINITY
# (caption, saved millimetres), in the row's order; OFF keeps the saved distance.
CHOICES = (('OFF', None), ('0.3m', 300), ('1m', 1000), ('1.5m', 1500), ('2m', 2000), ('2.5m', 2500), ('3.5m', 3500),
           ('5m', 5000), ('INF', INFINITY))


def _saved(camera):
    return camera.mod_value('snap_enabled'), camera.mod_value('snap_target')


def _choose(camera, guide, label, observe=None):
    assert _saved(camera) == (1, 1000), _saved(camera)
    index = [caption for caption, _ in CHOICES].index(label)
    kept = [1000]

    def expected(choice):
        kept.append(CHOICES[choice][1] or kept[-1])
        return int(choice != 0), kept[-1]
    nav.open_page(camera)
    if camera.focal_health().error == 0 and nav.state(camera).tab != nav.tab_index(camera, 'IMAGE QUALITY SETTING'):
        nav.rail_to(camera, nav.tab_index(camera, 'IMAGE QUALITY SETTING'))
    names = nav.walk_picker(camera, guide, ROW, lambda: _saved(camera), expected, only={index}, observe=observe)
    assert label in names, names
    nav.close_page(camera)
    assert _saved(camera) == (1, 1000) and camera.focal_health().error == 0, _saved(camera)


def _part(label):
    @walkthrough(f'Snap focus at {label} on the Focal page', role='test', feature='snap_focus')
    def distance(camera, guide):
        _choose(camera, guide, label)
    distance.walkthrough_factory = True
    return distance


@walkthrough('Snap focus OFF on the Focal page', role='test', feature='snap_focus')
def off(camera, guide):
    _choose(camera, guide, 'OFF', lambda camera, guide: observe_options(camera, guide, ITEM))


point_three_metres = _part('0.3m')
one_metre = _part('1m')
one_point_five_metres = _part('1.5m')
two_metres = _part('2m')
two_point_five_metres = _part('2.5m')
three_point_five_metres = _part('3.5m')
five_metres = _part('5m')
infinity = _part('INF')


@walkthrough('Snap focus at the hyperfocal distance', role='test', feature='snap_focus')
def hyperfocal(camera, guide):
    raise AssertionError('MF SNAP FOCUS lists no HYPERFOCAL on an X-Processor 4 body')


hyperfocal.walkthrough_environment = lambda: (
    'the X-Processor 4 lens code moves to no hyperfocal distance (lib/focus/xp4/preset), so the row lists none')

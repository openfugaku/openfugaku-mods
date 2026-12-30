"""X-T4 2.12: Fn1 bound to SNAP FOCUS moves the fitted lens to the saved distance in MF.

The X-S10's guide (xs10/walkthroughs/fn_snap.py) explains the path; this one checks the same on the X-T4, with the focus
selector for the focus mode and Fn1 for the button (SET UP > BUTTON/DIAL SETTING > FN1 BUTTON):
- in MF a press posts one request with the converted reference, the lens service resolves it and the body's focus
  read-back reaches the resolved target;
- after AF-S and MF again a press posts a request again;
- in AF-S lib/bindings leaves the press to stock and no request is posted."""
from importlib import import_module
import json
import struct

from fujimod.walkthroughs import walkthrough

from tools import firmware_registry, stock_facts

controls = import_module('decomp.mods.controls.walkthroughs.bodies.xt4_menu')
xs10 = import_module('decomp.mods.snap-focus.walkthroughs.bodies.xs10_button')

ADDRESSES = json.loads(stock_facts.firmware_file(firmware_registry.load('xt4-212'), 'mod-stock-addresses.json').read_text())['addresses']
SAVED_MM = 1000                  # snap_target's default: the card has no saved distance


def _s16(camera, name):
    return struct.unpack('<h', camera.read(int(ADDRESSES[name], 0), 2))[0]


def _snap(camera, guide, snaps):
    """Press Fn1 in MF: the `snaps`th request is posted. Its reference."""
    with guide.step(f'Press Fn1 in MF ({snaps})'):
        controls._press_fn1(camera)
        camera.wait_until(lambda: xs10._word(camera, 'snap_xp4_snaps') == snaps, 'SNAP FOCUS to post its request',
                          seconds=xs10.SECONDS)
    assert xs10._word(camera, 'snap_xp4_refusal') == 0
    return xs10._word(camera, 'snap_xp4_reference', signed=True)


def _focus_mode(camera, guide, mode, caption):
    with guide.step(f'Turn the focus selector to {caption}'):
        camera.set_focus_mode(mode)


@walkthrough('Snap the fitted lens to the saved distance with Fn1 on the X-T4', role='test')
def fn_snap_focus(camera, guide):
    _focus_mode(camera, guide, 'mf', 'M')
    controls._bind(camera, guide, controls.FN1_ROW, 'SNAP FOCUS')
    binding = controls._binding(camera, controls.FN1)
    assert binding != 0
    assert xs10._word(camera, 'snap_target', signed=True) == SAVED_MM
    assert xs10._word(camera, 'snap_xp4_snaps') == 0

    start = _s16(camera, 'lens_body_focus_position')
    unresolved = _s16(camera, 'lens_resolved_focus_target')
    reference = _snap(camera, guide, 1)

    def arrived():
        resolved = _s16(camera, 'lens_resolved_focus_target')
        return resolved != unresolved and _s16(camera, 'lens_body_focus_position') == resolved

    camera.wait_until(arrived, 'the lens to reach the resolved SNAP FOCUS target', seconds=xs10.SECONDS)
    with guide.step('The lens is at the 1 m target'):
        resolved = _s16(camera, 'lens_resolved_focus_target')
        assert resolved != start, (start, resolved)
        guide.report['snap_focus'] = dict(saved_mm=SAVED_MM, reference=reference, resolved=resolved, start=start)

    _focus_mode(camera, guide, 'afs', 'S')
    assert controls._binding(camera, controls.FN1) == binding
    _focus_mode(camera, guide, 'mf', 'M')
    assert _snap(camera, guide, 2) == reference

    _focus_mode(camera, guide, 'afs', 'S')
    left = xs10._left_to_stock(camera)
    with guide.step('In AF-S Fn1 keeps its stock function and SNAP FOCUS does nothing'):
        controls._press_fn1(camera)
        camera.wait_until(lambda: xs10._left_to_stock(camera) == left + 1, 'the press to reach stock',
                          seconds=xs10.SECONDS)
        assert xs10._word(camera, 'snap_xp4_snaps') == 2

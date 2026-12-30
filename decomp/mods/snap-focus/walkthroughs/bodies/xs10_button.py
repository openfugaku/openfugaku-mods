"""X-S10 3.11: REC BUTTON bound to SNAP FOCUS moves the fitted lens to the saved distance in MF.

SNAP FOCUS registers what a press does (lib/bindings fm_control_hold.h). A press of a button bound to SNAP FOCUS converts the
saved distance (FUJIMOD/SETTINGS.JSN [snap_focus] distance_m; the SD card has none, so the default 1 m) to a reference
coordinate through the stock distance tables and submits it through stock's own SNAPMF request.
The guide binds REC BUTTON (the movie record button) to SNAP FOCUS in SET UP >
BUTTON/DIAL SETTING in MF. lib/bindings asks at each press whether SNAP FOCUS acts, so the binding
stays while FOCUS MODE changes in the menu, and nothing watches the mode:
- in MF a press posts one request with the converted reference, the lens service resolves it and the body's focus
  read-back reaches the resolved target;
- after AF-S and MF again a press posts a request again;
- in AF-S lib/bindings leaves the press to stock, which starts a movie, and no request is posted. This is the last
  step: a movie started from a still mode records no time on this board, so the guide does not end it.
Fitted lens: the X-S10 adapter's stock lens (`fitted_lens`).
"""
from functools import cache
import json
from pathlib import Path
import struct

from fujimod.walkthroughs import walkthrough

from decomp.mods.controls.walkthroughs.bodies.xs10_menu import choose
from emulator.viewer.xe4_201.walkthrough import fitted_lens

ROOT = Path(__file__).resolve().parents[5]
REC = 1                          # controls ROWS index of REC BUTTON (fujimod_bindings[] index)
UNRESOLVED = -32768              # lens_resolved_focus_target before any SNAPMF request
SECONDS = 3.0


@cache
def _symbols():
    return json.loads((ROOT / 'decomp/mods/targets/xs10-311.json').read_text())['symbols']


def _s16(camera, name):
    return struct.unpack('<h', camera.read(int(_symbols()[name], 0), 2))[0]


def _word(camera, name, signed=False):
    return struct.unpack('<i' if signed else '<I', camera.read(camera.mod_address(name), 4))[0]


def _press_rec(camera, guide, title):
    with guide.step(title):
        camera.press('movie_recording_button', until=False)


def _binding(camera):
    return struct.unpack('<i', camera.read(camera.mod_address('fujimod_bindings') + 4 * REC, 4))[0]


def _left_to_stock(camera):
    """lib/bindings' count of a bound control's presses it left to stock."""
    return camera.word(camera.mod_address('bindings_xp4_counts') + 8)


def _snap(camera, guide, snaps):
    """Press the button in MF: the `snaps`th request is posted. Its reference."""
    _press_rec(camera, guide, f'Press the movie record button in MF ({snaps})')
    camera.wait_until(lambda: _word(camera, 'FM_FocusXp4_presetMoves') == snaps, 'SNAP FOCUS to post its request', seconds=SECONDS)
    assert _word(camera, 'FM_FocusXp4_presetRefusal') == 0
    return _word(camera, 'FM_FocusXp4_presetReference', signed=True)


@fitted_lens
@walkthrough('Snap the fitted lens to the saved distance with the movie record button on the X-S10', role='test')
def fn_snap_focus(camera, guide):
    with guide.step('Choose MF'):
        camera.set_focus_mode('mf')
    choose(camera, guide, REC, 'SNAP FOCUS')
    binding = _binding(camera)
    assert binding != 0
    assert _word(camera, 'snap_target', signed=True) == 1000, _word(camera, 'snap_target', signed=True)
    assert _word(camera, 'FM_FocusXp4_presetMoves') == 0
    assert _s16(camera, 'lens_resolved_focus_target') == UNRESOLVED

    start = _s16(camera, 'lens_body_focus_position')
    reference = _snap(camera, guide, 1)

    def arrived():
        resolved = _s16(camera, 'lens_resolved_focus_target')
        return resolved != UNRESOLVED and _s16(camera, 'lens_body_focus_position') == resolved

    camera.wait_until(arrived, 'the lens to reach the resolved SNAP FOCUS target', seconds=SECONDS)
    with guide.step('The lens is at the 1 m target'):
        resolved = _s16(camera, 'lens_resolved_focus_target')
        lens = camera.observe_lens()
        assert lens['body_focus_position'] == resolved, (lens, resolved)
        assert resolved != start, (start, resolved)
        guide.report['snap_focus'] = dict(saved_mm=1000, reference=reference, resolved=resolved, start=start)

    with guide.step('Choose AF-S'):
        camera.set_focus_mode('afs')
    assert _binding(camera) == binding, (_binding(camera), binding)
    with guide.step('Choose MF'):
        camera.set_focus_mode('mf')
    assert _snap(camera, guide, 2) == reference

    with guide.step('Choose AF-S'):
        camera.set_focus_mode('afs')
    still, left = camera.record_mode(), _left_to_stock(camera)
    _press_rec(camera, guide, 'Press the movie record button in AF-S')
    camera.wait_until(lambda: camera.record_mode() != still, "stock's movie recording to start", seconds=SECONDS)
    with guide.step('In AF-S the button starts a movie and SNAP FOCUS does nothing'):
        assert _left_to_stock(camera) == left + 1, (_left_to_stock(camera), left)
        assert _word(camera, 'FM_FocusXp4_presetMoves') == 2, _word(camera, 'FM_FocusXp4_presetMoves')

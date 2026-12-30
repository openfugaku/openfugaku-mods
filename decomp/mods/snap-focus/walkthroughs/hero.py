"""MF SNAP FOCUS card preview: one press of AE/AF-L moves focus to the preset."""
from fujimod.walkthroughs import walkthrough
from .distance import (DISTANCES, ITEM, _badge, _lens,
                       _saved, _select, _show_indicators, _signed, _wait, _runtime)

PRESET = 4  # The checked thin-lens scene is one declared plane at 2m.
NEAR = 1    # Deliberately focus near 0.3m before using the 2m preset.


def _reached(camera, index):
    lens = _lens(camera)
    pulses = DISTANCES[index][1]
    aim = pulses + (0 if lens['direction'] == 1 else camera.word('snap_reversal_offset'))
    return not lens['motion'] and abs(lens['position'] - aim) <= camera.word('snap_tolerance')


def _detail(camera):
    from tools.walkthroughs.framing.memory import main_image
    import numpy as np
    frame = main_image(camera)
    assert frame is not None and frame.rgb is not None
    rgb = np.asarray(frame.rgb, dtype=float)
    y, x = rgb.shape[0]//4, rgb.shape[1]//4
    luma = rgb[y:-y, x:-x] @ np.array([.299, .587, .114])
    return float(np.abs(np.diff(luma, axis=1)).mean())


@walkthrough('Prepare a 2m subject with near focus', role='test', feature='snap_focus')
def snap_hero_ready(camera, guide):
    with guide.step('Set the focus switch to MF'):
        camera.set_focus_mode('mf')
    _select(camera, guide, NEAR)
    camera.return_to_shooting()
    with guide.step('Focus near 0.3m'):
        camera.tap_control('af_ae_lock_button')
        _wait(camera, lambda: _reached(camera, NEAR), 'Native near-focus move did not finish')
    _wait(camera, lambda: _runtime(camera, 'ov_started') == _runtime(camera, 'ov_fired'),
          'Native near-focus badge timer did not finish')
    camera.shooting_menu()
    camera._capture(allow_selection_change=True)
    _select(camera, guide, PRESET)
    _show_indicators(camera, guide)
    target = DISTANCES[PRESET][1]
    _wait(camera, lambda: _saved(camera, PRESET, target), 'Native settings save did not finish')
    with guide.step('2m preset with deliberately near focus'):
        assert _signed(camera, camera.symbols['snap_target']) == target
        assert _reached(camera, NEAR), 'Choosing the 2m preset unexpectedly moved the lens'


@walkthrough('Snap to 2m', start_from=snap_hero_ready, role='hero', feature='snap_focus', hero=ITEM)
def snap_focus(camera, guide):
    from emulator.boards.profile import thaw
    imaging = camera.board.imaging_hardware
    projection = thaw(imaging['capture_color']['radiometry']['projection'])
    assert projection['subject_distance_mm'] == 2000
    label = DISTANCES[PRESET][0]
    with guide.step('Subject at 2m, focus near 0.3m', hold=1.5):
        assert camera.check(camera.session.sample(False))['ui']['mode'] == 3
        assert _reached(camera, NEAR)
        _badge(camera, PRESET)
        blurred = _detail(camera)
        guide.report['snap_scene_focus'] = dict(projection=projection,
            focus_axis=thaw(imaging['focus_axis']),
            defocused=_lens(camera), defocused_detail=blurred)
    with guide.step('Press AE/AF-L', hold=.6):
        camera.tap_control('af_ae_lock_button')
    _wait(camera, lambda: _reached(camera, PRESET), f'Native lens did not reach {label}')
    camera.wait_until(lambda: _detail(camera) > blurred * 1.15, 'visible sharpening of the 2m subject')
    with guide.step(f'Focused at {label}', hold=2, still=True):
        assert _reached(camera, PRESET)
        _badge(camera, PRESET, fired=True)
        focused = _detail(camera)
        guide.report['snap_scene_focus'].update(after=_lens(camera), focused_detail=focused)
        assert focused > blurred * 1.15, ('Snap did not visibly sharpen the 2m scene', blurred, focused)


@walkthrough('Snap Focus follows MF and the shooting display', start_from=snap_hero_ready,
             role='test', feature='snap_focus')
def badge_visibility(camera, guide):
    camera.set_display_level('standard')
    with guide.step('The snap preset appears with the MF symbols'):
        _badge(camera, PRESET)
    for mode in ('afs', 'afc'):
        with guide.step('The snap preset is hidden in ' + mode.upper()):
            camera.set_focus_mode(mode)
            _badge(camera, PRESET, absent=True)
    camera.set_focus_mode('mf')
    with guide.step('The snap preset returns in MF'):
        _badge(camera, PRESET)
    with guide.step('The snap preset hides with the shooting symbols'):
        camera.set_display_level('info_off')
        _badge(camera, PRESET, absent=True)
    with guide.step('The snap preset returns with the shooting symbols'):
        camera.set_display_level('standard')
        _badge(camera, PRESET)

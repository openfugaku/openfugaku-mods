"""X-T4 2.12: FRAMING GUIDELINE in I.Q. > SHAPE & ASPECT and in SET UP > SCREEN SET-UP, every value through the keypad,
and one mod guide on the shooting display (stock's own guides are stock's to draw).

The two menu guides are the X-T3's: the X-T4 compiles its Focal page and answers its navigation."""
from importlib import import_module

from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt4_212 import focal_nav as nav

shared = import_module('decomp.mods.framing-guideline.walkthroughs.bodies.xt3_menu')
# Pixels of the 900x600 LCD frame a guide must change: its lines are 2 pixels wide and span the frame.
GUIDE_PIXELS = 1500


def _live_view(camera):
    import numpy as np
    camera.capture()
    frame = camera._frame
    return np.frombuffer(bytes(frame['rgba']), dtype=np.uint8).reshape(frame['height'], frame['width'], 4)[:, :, :3].astype(int)


def _changed(before, after):
    import numpy as np
    return np.abs(after - before).max(axis=2) > 24


def _choose(camera, caption):
    nav.open_page(camera)
    nav.enter_group(camera, 'SHAPE & ASPECT')
    nav.set_row(camera, 'FRAMING GUIDELINE', caption)
    nav.close_page(camera)


@walkthrough('Choose FRAMING GUIDELINE on the X-T4', role='test')
def framing_guideline_row(camera, guide):
    shared.framing_guideline_row(camera, guide)


@walkthrough('Choose SCREEN SET-UP > FRAMING GUIDELINE on the X-T4', role='test')
def screen_set_up_framing_guideline(camera, guide):
    shared.screen_set_up_framing_guideline(camera, guide)


@walkthrough('See a framing guide over live view on the X-T4', role='test')
def guide_in_live_view(camera, guide):
    """lib/menu/screen-overlays clips live-view painters to a corner on the X-T4 unless they ask for the frame."""
    camera.capture()
    assert nav.mod_int(camera, 'shape_guide') == -1
    plain = _live_view(camera)
    with guide.step('Choose FRAMING GUIDELINE > DYNAMIC SYMMETRY'):
        _choose(camera, 'DYNAMIC SYMMETRY')
    try:
        camera.wait_until(lambda: _changed(plain, _live_view(camera)).sum() >= GUIDE_PIXELS, 'the guide', seconds=4)
    except TimeoutError:
        pass
    with guide.step('The guide spans the shooting display'):
        drawn = _changed(plain, _live_view(camera))
        rows, columns = drawn.nonzero()
        assert drawn.sum() >= GUIDE_PIXELS, ('the guide is not on the screen', int(drawn.sum()))
        assert columns.min() < 90 and columns.max() > 810 and rows.min() < 60 and rows.max() > 540, (
            columns.min(), columns.max(), rows.min(), rows.max())
    with guide.step('Live view still shows through the lines after many redraws'):
        import numpy as np
        camera._run_for(2_000_000_000)
        after = _live_view(camera)
        # Each pass draws into a surface stock does not clear: lines blended again every time turn solid white.
        shade = float(np.median(after[_changed(plain, after)]))
        assert shade < 240, ('the lines are solid white', shade)
    with guide.step('Choose FRAMING GUIDELINE > STOCK GUIDE'):
        _choose(camera, 'STOCK GUIDE')
    try:
        camera.wait_until(lambda: not _changed(plain, _live_view(camera)).any(), 'the guide to go', seconds=4)
    except TimeoutError:
        pass
    with guide.step('The shooting display is as before'):
        assert not _changed(plain, _live_view(camera)).any(), int(_changed(plain, _live_view(camera)).sum())

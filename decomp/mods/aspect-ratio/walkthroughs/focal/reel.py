"""The release's Shooting tools reel (tools/walkthroughs/release-heroes.json) on an X-Processor 4 body whose Focal page
lists stock's menu: 65:24 chosen with the keys, a photograph at that shape, and the same photograph in playback.

The guides carry the shared reel's names (../reel.py). Its two chapters need what these bodies do not have, so they
are reported as not applicable with that reason."""
from fujimod.walkthroughs import walkthrough

from emulator.viewer.xt3_511 import focal_nav as nav
from tools.walkthroughs.applicability import needs_built, needs_linked
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.heroes import scenario

ROW, WIDE = 'ASPECT RATIO', '65:24 TX-1 (XPAN)'
RATIO = 65 / 24
MACROBLOCK = 16                 # the crop's rows are a multiple of it


@still_capture_inputs
@walkthrough('Shoot and review a 65:24 photo', role='test')
def shooting(camera, guide):
    camera.prepare_still_capture()
    camera.start_scene()
    camera.set_focus_mode('mf')
    with scenario(guide, 'reel-wide-playback'):
        nav.open_page(camera)
        with guide.step(f'Choose {ROW} > {WIDE}'):
            nav.set_row(camera, ROW, WIDE)
        nav.close_page(camera)
        with guide.step('Take a photograph at 65:24'):
            photo = camera.take_photo()
            width, height = photo['dimensions']
            assert abs(height - width / RATIO) <= MACROBLOCK, (width, height)
        with guide.step('Review the 65:24 photograph'):
            shown = camera.enter_playback(photo)
            assert shown['path'].upper() == photo['path'].upper(), (shown['path'], photo['path'])
            assert tuple(shown['dimensions']) == (width, height), (shown['dimensions'], width, height)
    assert camera.focal_health().error == 0


@needs_built('highlight-meter')
@needs_linked('highlight_picker')
@walkthrough('Set HIGHLIGHT photometry in the shooting menu', start_from=shooting, role='test')
def highlight(camera, guide):
    """HIGHLIGHT is a fourth choice of stock's PHOTOMETRY list where highlight-meter adds it there."""
    raise AssertionError('An X-Processor 4 build has HIGHLIGHT METERING as a row of its own, not in PHOTOMETRY')


@needs_built('raw-teleconverter')
@walkthrough('Shoot and review a teleconverted 65:24 FINE+RAW photo', start_from=shooting, role='test')
def raw_teleconverter(camera, guide):
    raise AssertionError('RAW Teleconverter has no X-Processor 4 port to walk')

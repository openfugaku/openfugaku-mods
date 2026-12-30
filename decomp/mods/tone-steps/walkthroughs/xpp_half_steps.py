"""TONE STEPS on an X-Processor Pro body: TONE CURVE's screen moves HIGHLIGHTS and SHADOWS by half steps.

Stock has no half step, so its setting keeps the whole value beside it, toward zero, and the half step
itself is saved in FUJIMOD/SETTINGS.JSN."""
import struct

from decomp.mods.tone_curve.walkthroughs.bodies.xpp import screen
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs import saved_settings
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.settings_save import wait_saved

SECTION = 'tone-steps'
MEMBERS = ('highlight_tenths', 'shadow_tenths')


def linked_half(camera, axis):
    """The half step the imaging hook uses, in half units; 0 for a whole value (tone_steps_word)."""
    word = camera.word(camera.symbols['tone_steps'] + 4 * axis)
    return struct.unpack('b', bytes([word & 0xff]))[0]


def _axis(axis):
    name = screen.NAMES[axis]

    @needs_linked('tone_steps_xpp_select', 'tone_curve_item')
    @walkthrough(f'Set {name} +0.5 in TONE CURVE', role='test')
    def run(camera, guide):
        screen.open_screen(camera, guide)
        screen.choose(camera, axis)
        zero = screen.stock_bytes(camera)[axis]
        with guide.step(f'Press UP once: {name} +0.5'):
            assert screen.press_value(camera, 'up', axis) == .5
            assert linked_half(camera, axis) == 1
            assert screen.stock_bytes(camera)[axis] == zero, 'stock keeps 0 under +0.5'
        with guide.step('Press UP again: a whole step is stock\'s own'):
            assert screen.press_value(camera, 'up', axis) == 1
            assert linked_half(camera, axis) == 0
            one = screen.stock_bytes(camera)[axis]
            assert one != zero
        screen.keep(camera, guide, axis, .5, {.5: zero})
        camera.return_to_shooting()

        def saved():
            document = saved_settings.saved(camera)
            return isinstance(document, dict) and document.get(SECTION, {}).get(MEMBERS[axis]) == 5
        wait_saved(camera, 'tone_steps_settings', saved, f'{name} +0.5 saved', seconds=15)
        assert screen.open_screen(camera, guide)['initial'][axis] == .5
        camera.press('back', navigation=True, capture=False)
        camera.return_to_shooting()
    run.walkthrough_factory = True
    return run


highlights = _axis(0)
shadows = _axis(1)

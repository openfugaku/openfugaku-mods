"""Native RAW HIGHLIGHT exposure-compensation captures."""
from fractions import Fraction

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from .photometry import choose, choice_count, ready, photometry_value
from .photos import photograph


def _compensation(ev, name):
    @still_capture_inputs
    @walkthrough(f'RAW HIGHLIGHT exposure compensation {ev:+d} EV',
                 start_from=ready, feature='highlight_metering')
    def compensation(camera, guide):
        if choice_count(camera) != 5:
            raise AssertionError('This RAW HIGHLIGHT guide requires the RAW HIGHLIGHT image')
        choose(camera, guide, 4)
        def verify(camera, guide):
            identifier = 'exposure_compensation_dial'
            position = next(row['id'] for row in camera.control_positions(identifier)
                            if Fraction(row['id'].replace('−', '-')) == ev)
            before = camera.word(camera.symbols['ui_input_settings'] + 0x98)
            moved = camera.control_position(identifier) != position
            with guide.action():
                camera.set_control_position(identifier, position,
                    lambda: not moved or camera.word(camera.symbols['ui_input_settings'] + 0x98) != before)
            with guide.step(f'RAW HIGHLIGHT with {ev:+d} EV compensation'):
                assert photometry_value(camera) == 4
            exposure = photograph(camera, guide, 4)
            camera.tap_physical('playback_button', navigation=True)
            camera.return_to_shooting()
            assert exposure['compensation'] == ev
            guide.report['exposure_compensation'] = exposure

        camera.verify_option('highlight_picker', 4, verify)

    compensation.__name__ = name
    return compensation


raw_highlight_compensation = _compensation(-1, 'raw_highlight_compensation')
zero_ev_compensation = _compensation(0, 'zero_ev_compensation')
positive_ev_compensation = _compensation(1, 'positive_ev_compensation')

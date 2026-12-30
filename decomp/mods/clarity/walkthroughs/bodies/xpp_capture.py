"""Select and apply every CLARITY value on a 24 MP X-Processor Pro body (X-T20, X-T2), then capture and
play back a JPEG."""
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.framing.outcomes import select_choice

SIZE = (6000, 4000)


def _word(camera, name):
    return camera.word(camera.symbols[name])


def _signed(camera, name):
    word = _word(camera, name)
    return word - (1 << 32) if word >> 31 else word


def _capture(camera, guide, values):
    with guide.step('Set the focus switch to MF'):
        camera.set_focus_mode('mf')
    camera.prepare_still_capture()
    results = {}
    for value in values:
        camera.return_to_shooting()
        label = f'{value:+d}' if value else '0'
        choice = 5 - value
        with guide.step(f'Choose CLARITY {label}'):
            camera.open_menu_item(ref(menu='clarity_item'))
            select_choice(camera, choice)
        camera.press('menu')

        def verify(camera, guide):
            before = _word(camera, 'clarity_shots')
            camera.return_to_shooting()
            with guide.step(f'Take a photograph with CLARITY {label}'):
                assert _signed(camera, 'clarity_value') == value
                photo = camera.take_photo()
                assert _word(camera, 'clarity_shots') == before + bool(value)
                assert _word(camera, 'xpp_still_aborted') == 0
                if value:
                    assert _word(camera, 'clarity_last_status') == 0
                    assert _signed(camera, 'clarity_last_value') == value
            with guide.step(f'View the photograph with CLARITY {label}'):
                playback = camera.enter_playback(photo)
                assert playback['path'] == photo['path']
                assert playback['dimensions'] == SIZE
            results[label] = dict(value=value, path=photo['path'], dimensions=SIZE)

        camera.verify_option('clarity_item', choice, verify)
    guide.report['clarity'] = results


@still_capture_inputs
@walkthrough('Shoot with CLARITY set to 0')
def zero(camera, guide):
    _capture(camera, guide, (0,))


@still_capture_inputs
@walkthrough('Shoot with CLARITY +1 through +3')
def positive(camera, guide):
    _capture(camera, guide, (1, 2, 3))


@still_capture_inputs
@walkthrough('Shoot with CLARITY +4 and +5')
def strongest_positive(camera, guide):
    _capture(camera, guide, (4, 5))


@still_capture_inputs
@walkthrough('Shoot with CLARITY -1 through -3')
def negative(camera, guide):
    _capture(camera, guide, (-1, -2, -3))


@still_capture_inputs
@walkthrough('Shoot with CLARITY -4 and -5')
def strongest_negative(camera, guide):
    _capture(camera, guide, (-4, -5))

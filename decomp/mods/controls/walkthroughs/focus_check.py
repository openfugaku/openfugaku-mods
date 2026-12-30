"""Passive pixel oracle for the default stock MF focus-check window.

Expected coordinates are independent of the source renderer.
"""
import numpy as np


def shooting_frame(camera):
    state = camera.session.state
    assert state['ui']['mode'] == 3 and not state['ui']['busy'] and not state['ui']['pending'], state['ui']
    from tools.walkthroughs.framing.memory import main_image
    frame = main_image(camera)
    assert frame is not None and frame.rgb is not None, 'No native shooting image'
    assert frame.rgb.shape == (480, 720, 3), frame.state
    assert float(frame.rgb.std()) > 5, 'The shooting image is blank'
    return frame.rgb.copy()


def expected_focus(normal):
    # Default MF input window: x=735, width=1002. Transmitted sensor
    # 0B/0C=1010, 0D/0E=682; the declared field is 2496 by 3344.
    rows, columns = normal.shape[:2]
    xx = (2*735*columns + (2*np.arange(columns)+1)*1002)//(2*2496)
    yy = (2*1010*rows + (2*np.arange(rows)+1)*1364)//(2*3344)
    return normal[yy[:, None], xx]


def assert_pixels(actual, expected):
    assert actual.shape == expected.shape
    error = float(np.abs(actual.astype(float) - expected).mean())
    # Resampling an already packed 4:2:2 baseline introduces pair/phase error.
    # The scene is fixed, so larger differences cannot qualify a result.
    assert error < 3, f'Published scene differs from the expected field: mean RGB error {error:.3f}'


def wait_for_pixels(camera, expected, description):
    # Stock can clear expand_mag and finish an OSD copy before the next
    # sensor/image DMA presents the restored field. Wait for that result.
    def arrived():
        try:
            assert_pixels(shooting_frame(camera), expected)
        except AssertionError:
            return False
        return True
    try:
        camera.wait_until(arrived, description)
    except TimeoutError:
        from PIL import Image
        Image.fromarray(expected).save(camera.output / 'expected-focus.png')
        Image.fromarray(shooting_frame(camera)).save(camera.output / 'observed-focus.png')
        raise
    assert_pixels(shooting_frame(camera), expected)


def stock_focus_check(camera, guide):
    from tools.walkthroughs.framing.exposure import manual_exposure
    manual_exposure(camera, guide)
    base = camera.symbols['ui_input_settings']
    expansion = lambda: camera.board.read_memory(base + 0x674, 1, 0)[0]
    with guide.step('Set the focus selector to M'):
        camera.set_focus_mode('mf')
        assert camera.word(base + 0x54) == 0
        assert expansion() == 0
        normal = shooting_frame(camera)
    expected = expected_focus(normal)
    assert float(np.abs(normal.astype(float) - expected).mean()) > 10, 'Scene cannot distinguish focus magnification'
    with guide.step('Press the command control to check focus'):
        camera.tap_control('command_control')
        camera.wait_until(lambda: expansion() != 0, 'Focus check open')
        wait_for_pixels(camera, expected, 'Magnified image DMA on screen')
    with guide.step('Press the command control to return'):
        camera.tap_control('command_control')
        camera.wait_until(lambda: expansion() == 0, 'Focus check closed')
        wait_for_pixels(camera, normal, 'Restored full-view image DMA on screen')

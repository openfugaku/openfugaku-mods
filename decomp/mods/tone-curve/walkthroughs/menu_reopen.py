"""TONE CURVE's screen returns to the Focalized menu."""
from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.target import built

from . import tone_curve as tone


# The guide returns to the Focalized menu, so it needs a build with focalized-ui.
if built('focalized-ui'):
    @still_capture_inputs
    @walkthrough('TONE CURVE returns to the Focalized menu', role='test',
                 feature='tone_curve')
    def tone_curve_menu_return(camera, guide):
        camera.set_focus_mode('mf')
        camera.prepare_still_capture()
        tone.open_screen(camera)
        tone.choose(camera, 0)
        record = dict(frame=None, presses=[], profile=tone.profile(camera))
        for _ in range(9):
            current = tone.state(camera)['value'][0]
            if current == .5:
                break
            tone.step_value(camera, guide, 0, 'up' if current < .5 else 'down', record,
                            still=False, live_check=False)
        else:
            raise AssertionError('TONE CURVE did not reach 0.5')
        tone.wait_idle(camera)
        camera.press('menu')
        tone.wait_screen(camera, False)
        with guide.step('The menu returns after TONE CURVE'):
            camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board),
                              'Focalized menu after TONE CURVE', seconds=10)
            assert camera.session.sample(False)['ui']['mode'] == 3
            assert tone.stock(camera)[0] == .5
        tone.open_screen(camera)
        tone.choose(camera, 0)
        record = dict(frame=None, presses=[], profile=tone.profile(camera))
        tone.step_value(camera, guide, 0, 'up', record, still=False, live_check=False)
        tone.wait_idle(camera)
        camera.press('back')
        tone.wait_screen(camera, False)
        with guide.step('DISP/BACK returns to the menu with the kept value'):
            camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board),
                              'Focalized menu after canceling TONE CURVE', seconds=10)
            assert tone.stock(camera)[0] == .5
        with guide.step('MENU after a photograph and playback'):
            camera.return_to_shooting()
            photo = camera.take_photo()
            camera.enter_playback(photo)
            camera.half_press_shutter()
            camera.return_to_shooting()
            camera.press('menu')
            camera.wait_until(lambda: camera.focalized_ui_menu.open(camera.board),
                              'Focalized menu after playback', seconds=10)

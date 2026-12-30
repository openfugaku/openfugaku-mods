"""Cold boot with manual focus retained in both the switch and saved settings."""
from fujimod.walkthroughs import walkthrough
from .distance import _badge, _input_setting


@walkthrough('Boot with the focus switch on MF', role='test', feature='snap_focus')
def manual_focus(camera, guide):
    with guide.step('Set the focus switch to MF'):
        camera.set_focus_mode('mf')
        camera.set_display_level('standard')
        _badge(camera, 2)
    with guide.fixture('Turn POWER off and cold boot with the focus switch still on MF'):
        camera.power_cycle()
        settings = camera.symbols['ui_input_settings']
        camera.wait_until(lambda: _input_setting(camera, 'focus_mode') == 0
                          and camera.word(settings + 0x6ec) == 0,
                          'retained MF switch applied to the shooting settings',
                          seconds=3, track_frames=False)
    with guide.step('View the manual-focus shooting display'):
        assert camera.control_position('focus_mode_selector') == 'M'
        assert _input_setting(camera, 'focus_mode') == 0
        assert camera.word(settings + 0x6ec) == 0
        assert _input_setting(camera, 'disp_mode') in (0, 8)
        _badge(camera, 2)
    with guide.step('Press MENU/OK'):
        camera.shooting_menu()
        assert camera.menu_is_open()
    with guide.step('Return to shooting'):
        camera.return_to_shooting()
        assert not camera.menu_is_open()
        _badge(camera, 2)


@walkthrough('Boot with manual focus and 65:24', role='test', feature='snap_focus')
def panoramic(camera, guide):
    from tools.walkthroughs.framing.outcomes import apply_menu_choice, assert_recording
    # SETTINGS.JSN applies after REC is idle; a choice made before it would
    # be replaced by the card's value. (The card may hold no screen section,
    # so this waits for the load, not for a found section.)
    loaded = camera.symbols['shape_settings'] + 32
    camera.wait_until(lambda: camera.word(loaded + 20) and camera.word(loaded) in (2, 3),
                      'loaded card settings: shape_settings')
    apply_menu_choice(camera, guide, 'shape_aspect_item', 1, '65:24')
    camera.return_to_shooting()
    with guide.step('View the 65:24 shooting frame'):
        assert_recording(camera, 1)
    manual_focus(camera, guide)
    with guide.step('View the retained 65:24 frame after the MF boot'):
        camera.set_display_level('standard')
        assert_recording(camera, 1)

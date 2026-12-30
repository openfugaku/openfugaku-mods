"""Display levels on FocalUI sliders or the body's stock adjustment screen."""
from decomp.mods.lib.resources.stock_choice_inputs import display_levels
from fujimod.walkthroughs import ref, walkthrough
from tools.walkthroughs.applicability import needs_capability, needs_stock


SETTINGS = ((7, 'LCD BRIGHTNESS'), (8, 'LCD COLOR'))
SCREEN_SET_UP = 0x79


def _value(camera, setting):
    from emulator.testbed.guest_calls import guest_call
    return guest_call(camera.board, camera.symbols[
        'ui_setting_get_current_profile_value_forward'], setting, 0)


def _stock_rows(camera, key):
    """SCREEN SET-UP's stock row for `key`: a mod's row reports its own keys."""
    return [row for row in camera.menu()['raw_items'] if row['value'] == key and not row['menu_item']]


def _level(camera, key):
    return next(row['current_value'] for row in _stock_rows(camera, key))


def _picture(camera):
    """The LCD frame's picture area, right of the slider and between the
    title and the footer."""
    from io import BytesIO
    import numpy as np
    from PIL import Image
    frame = camera.board.scanout(1, png=True)
    pixels = np.asarray(Image.open(BytesIO(frame.png)).convert('RGB')).astype(int)
    height, width = pixels.shape[:2]
    return pixels[height // 4:height * 3 // 4, width // 3:width * 5 // 6]


def _lcd_scene(camera):
    """Stock's LCD adjustment scene on this firmware."""
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_scenes import names
    return names(Corpus(camera.catalog.firmware_id))['UILIB_SUB_SCR_LCDSET']


def _wait_stock(camera):
    scene = _lcd_scene(camera)
    camera.wait_until(lambda: not camera.focalized_ui_display.owns_display(camera.board)
                      and camera.render_probe()['current_page'] == scene,
                      "stock's LCD adjustment", seconds=15, track_frames=False)


def _open(camera, key):
    camera.select_menu_item(ref(menu='ui_screen_setup_node', key=key))
    camera.press('ok', navigation=True, capture=False)
    _wait_stock(camera)


def _wait_menu(camera, key):
    camera.wait_until(lambda: camera.focalized_ui_display.owns_display(camera.board)
                      and camera.focalized_ui_menu.open(camera.board)
                      and camera.menu()['selected_item']['value'] == key,
                      'GL SCREEN SET-UP on the row', seconds=15, track_frames=False)


def _step(camera, steps):
    for _ in range(abs(steps)):
        camera.press('up' if steps > 0 else 'down', capture=False)
        camera.board.run(20_000_000)


def _brightness_slider(camera, guide, key, setting, other, shooting_page):
    """Exercise a FocalUI display slider without changing its neighboring setting."""
    from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive

    panel = camera.setting_name(setting)
    peer = camera.setting_name(other)
    original, unchanged = _value(camera, panel), _value(camera, peer)

    def press(button, level=None):
        _press_camera_contact(camera, button)
        if level is None:
            _wait_menu(camera, key)
            camera.wait_until(lambda: camera.render_probe()['ui_mode'] == camera.catalog.modes['setup'],
                              'SET-UP after brightness adjustment', seconds=5, track_frames=False)
        else:
            camera.wait_until(lambda: camera.menu()['screen_kind'] == 'live_slider'
                              and camera.menu()['raw_items'][0]['current_value'] == level,
                              f'brightness slider at {level}', seconds=3, track_frames=False)
            if button == 'ok':
                # The record mode flag changes before the camera accepts shooting keys.
                camera.wait_until(lambda: camera.render_probe()['ui_mode'] == camera.catalog.modes['record']
                                  and camera.render_probe()['current_page'] == shooting_page,
                                  'live view behind brightness', seconds=5, track_frames=False)
        assert camera.focalized_ui_display.owns_display(camera.board)
        assert _value(camera, peer) == unchanged

    def move(start, end):
        direction = 1 if start < end else -1
        for level in range(start + direction, end + direction, direction):
            press('up' if direction == 1 else 'down', level)
            assert _value(camera, panel) == level

    with _require_stock_cursor_inactive(camera):
        camera.select_menu_item(ref(menu='ui_screen_setup_node', key=key))
        with guide.step('Preview the brightness range and cancel'):
            press('ok', original)
            move(original, 0)
            move(0, 10)
            press('back')
            assert _value(camera, panel) == original
        with guide.step('Save a level and reopen on the saved step'):
            saved = original + (1 if original < 10 else -1)
            press('ok', original)
            move(original, saved)
            press('ok')
            assert _value(camera, panel) == saved
            press('ok', saved)
            move(saved, original)
            press('ok')
            assert _value(camera, panel) == original


def _levels(key, title):
    @walkthrough('Set every ' + title + ' level over live view and cancel')
    def levels(camera, guide):
        shooting_page = camera.render_probe()["current_page"]
        shooting = _picture(camera)
        camera.open_menu_item(ref(menu='ui_setup_menu_node', key=SCREEN_SET_UP))
        if not _stock_rows(camera, key):
            with guide.step('SCREEN SET-UP has no ' + title + ' on this body', hold=.05):
                return
        if key == 7 and 'LCD_BRIGHTNESS' in display_levels(camera.catalog.firmware_id):
            peer = 'UI_SETP_LCD_CHROMA' if _stock_rows(camera, 8) else 'UI_SETP_EVF_BRIGHTNESS'
            return _brightness_slider(camera, guide, key, 'UI_SETP_LCD_BRIGHTNESS', peer, shooting_page)
        original = _level(camera, key)
        _open(camera, key)
        with guide.step(title + ': live view behind the slider', hold=.05):
            picture = _picture(camera)
            assert picture.std() > 20, picture.std()
            assert abs(picture - shooting).mean() < 24, abs(picture - shooting).mean()
        _step(camera, 10 - original)
        camera.press('back', capture=False)
        _wait_menu(camera, key)
        with guide.step('Cancel keeps the opening level', hold=.05):
            assert _level(camera, key) == original
        level = original
        for value in [*range(11), original]:
            _open(camera, key)
            _step(camera, value - level)
            with guide.step(title + ': ' + format(value - 5, '+d').replace('+0', '0'), hold=.05):
                camera.press('ok', capture=False)
                _wait_menu(camera, key)
                camera.wait_until(lambda: _level(camera, key) == value, title + ' level',
                                  seconds=5, track_frames=False)
            level = value
    levels.walkthrough_factory = True
    return levels


brightness = _levels(*SETTINGS[0])
color = _levels(*SETTINGS[1])

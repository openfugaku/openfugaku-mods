"""A live-view mod screen over every shooting display (issue 2996).

TONE CURVE, Film Editor and the film picker draw over live view: lib/menu
moves stock from its REC shooting scene to RECMENU, which shows live view
and none of stock's shooting display. Each DISP/BACK level and the
viewfinder has its own REC scene, so a guide opens the screen over each level
and in the viewfinder and checks stock is on RECMENU with nothing of its own
drawn under the screen."""
from io import BytesIO

import numpy as np
from PIL import Image

from emulator.viewer.shutter import TICKS_PER_SECOND
from tools.walkthroughs.applicability import has_capability
from tools.walkthroughs.card_json import card_json

DISPLAY_NAMES = {'standard': 'standard', 'info_off': 'information-off', 'info_panel': 'information panel'}
# Stock's eye-sensor switch lights the new panel within about 700 ms.
EYE_SWITCH_MS = 1000
# Luma (0..255) differences at or below this are the same pixel.
SAME_LUMA = 8
SETTLE_MS, SETTLE_TRIES = 250, 12


def record_menu_scene(camera):
    from tools.bringup.locators.corpus import Corpus
    from tools.bringup.locators.menu_scenes import names
    return names(Corpus(camera.catalog.firmware_id))['UILIB_SUB_SCR_RECMENU']


def wait_ms(camera, milliseconds, description):
    target = camera.board.virtual_ticks + milliseconds * TICKS_PER_SECOND // 1000
    camera.wait_until(lambda: camera.board.virtual_ticks >= target, description,
                      seconds=milliseconds / 1000 + 1, until_tick=target, track_frames=False)


def _luma(camera):
    png = camera._capture(allow_selection_change=True).png()
    return np.asarray(Image.open(BytesIO(png)).convert('L'), dtype=np.int16)


def _settled_luma(camera):
    """The picture once two captures SETTLE_MS apart agree: the first capture
    after a screen opens can still be the menu it replaced."""
    picture = _luma(camera)
    for _ in range(SETTLE_TRIES):
        wait_ms(camera, SETTLE_MS, 'the screen settling')
        previous, picture = picture, _luma(camera)
        if np.array_equal(previous, picture):
            return picture
    raise AssertionError(f'the screen did not settle within {SETTLE_TRIES * SETTLE_MS} ms')


def eye_at_finder(camera, present):
    """Hold the eye sensor's detect bit: byte 1 bit 0 of the one register/status
    target of control bus 0 (catalog-declared). Stock polls it and switches."""
    native = getattr(camera.board, 'native', None) or camera.board._native
    targets = card_json(native.serial_state('control_bus0'))['engine']['parts']['status']
    assert len(targets) == 1, ('Expected one eye-sensor status target', targets)
    native.serial_status_input('control_bus0', targets[0]['address'], 1, int(present))


def eye_sensor(camera, on):
    """Stock's own eye-sensor switch: the USB debug key line "EYE_SEN ON"
    reaches usb_debug_event_name_callback(key, value, 0). The emulator has no
    USB connect, so the guide calls the callback with the parsed words, just
    below the scanner-context stub in the mod region's unused tail."""
    from emulator.testbed.guest_calls import guest_call
    value = b'ON' if on else b'OFF'
    text = camera.board.scoped_scanner_context[0] - 0x40
    camera.board.write_memory(text, b'EYE_SEN\0' + value + b'\0')
    assert guest_call(camera.board, camera.symbols['usb_debug_event_name_callback'],
                      text, text + len('EYE_SEN') + 1, 0, timeout_instructions=400_000_000)
    wait_ms(camera, EYE_SWITCH_MS, 'the eye-sensor switch')


def electronic_finder(camera):
    """With the eye at the finder: a hybrid finder (the X100T's) starts
    optical, with no live view in its panel and stock's optical-finder scenes;
    its viewfinder selector toggles the electronic finder."""
    from .framing.memory import main_image
    if 'viewfinder_selector' not in camera.physical_controls():
        return
    def live():
        with camera.display_output('viewfinder'):
            return main_image(camera, pixels=False) is not None
    if live():
        return
    # The action's screenshot reads an LCD or HDMI OSD, so press outside the
    # viewfinder output.
    with camera.guide.action():
        camera.set_input('viewfinder_selector', 'pressed', edge=True)
        camera.set_input('viewfinder_selector', 'released', edge=False)
    camera.wait_until(live, 'the electronic viewfinder', seconds=5)


def over_each_display(camera, guide, title, open_screen, close_screen):
    """Open the screen over every DISP/BACK level, then in the viewfinder.

    The screen draws the same pixels over each level. Over the levels with
    live view the whole picture matches the standard level's; over the
    information panel, which has no live view, no pixel is brighter than over
    live view, so no panel tile shows through."""
    scene = record_menu_scene(camera)
    reference = None
    levels = camera.display_levels()
    assert len(levels) > 1, 'the body has one shooting display'
    for level in levels:
        camera.set_display_level(level)
        open_screen()
        with guide.step(f'{title} over the {DISPLAY_NAMES[level]} display'):
            current = camera.render_probe()['current_page']
            assert current == scene, f'{level}: stock scene {current:#x}, not RECMENU {scene:#x}'
            picture = _settled_luma(camera)
            if reference is None:
                reference = picture
            else:
                if level == 'info_panel':
                    # No live view: the screen's translucent boxes blend
                    # darker over black, and nothing may be brighter.
                    same = picture <= reference + SAME_LUMA
                else:
                    same = np.abs(picture - reference) <= SAME_LUMA
                rows, columns = np.nonzero(~same)
                assert not rows.size, (
                    f'{level}: {rows.size} pixels differ from the screen over the standard display, '
                    f'within x {columns.min()}..{columns.max()}, y {rows.min()}..{rows.max()}')
        close_screen()
        camera.return_to_shooting()
    camera.set_display_level(levels[0])
    if has_capability(camera, 'viewfinder') and 'usb_debug_event_name_callback' in camera.symbols:
        # After every LCD level, so a body whose viewfinder the emulator does
        # not model (the X-E2 4.11's panel SPI) still checks each of them.
        open_screen()
        with guide.step(f'{title} in the viewfinder and back'):
            eye_sensor(camera, True)
            electronic_finder(camera)
            # Captures read the LCD: the viewfinder's scene is the check.
            camera.wait_until(lambda: camera.render_probe()['current_page'] == scene,
                              'RECMENU in the viewfinder', seconds=4, track_frames=False)
            eye_sensor(camera, False)
            camera.wait_until(lambda: camera.render_probe()['current_page'] == scene,
                              'RECMENU back on the LCD', seconds=4, track_frames=False)
        close_screen()
        camera.return_to_shooting()

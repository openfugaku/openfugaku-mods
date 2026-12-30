"""Qualify the FocalUI HDMI Playback aspect picker on both EXR II targets."""

from io import BytesIO

from fujimod.walkthroughs import ref, walkthrough
from PIL import Image, ImageDraw
from emulator.testbed.guest_calls import guest_call
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.fixtures import card_files
from tools.walkthroughs.photos import saved_photos
from tools.walkthroughs.target import firmware_id

from .hero import _page_text, _wait_focalized_ui_page
from .live_sliders import _value


def _hdmi_photo():
    image = Image.new('RGB', (3000, 2000), (65, 127, 177))
    drawing = ImageDraw.Draw(image)
    drawing.rectangle((0, 0, 2999, 499), fill=(206, 177, 66))
    drawing.rectangle((0, 1500, 2999, 1999), fill=(53, 140, 97))
    stream = BytesIO()
    image.save(stream, format='JPEG', quality=90)
    return stream.getvalue()


@card_files({'DCIM/100_FUJI/DSCF0001.JPG': _hdmi_photo()})
@needs_linked('Focalized_directPlaybackAspect', 'hdmi_rec_enabled')
@walkthrough('Change HDMI Playback aspect with the stock cursor closed',
             role='test', feature='focalized_ui')
def display_aspect(camera, guide):
    setting, output, redraw, cursor_activation = {
        'x70-110': (0x343, 0x00cbd670, 0x0105cde8, 0x00f5bcc8),
        'xe2-411': (0x33d, 0x00cd4968, 0x01072224, 0x00f7387c),
    }[camera.catalog.entry['id']]
    from emulator.viewer.x70_110.playback import PLAYBACK_LCD_PAGES
    playback_scenes = (PLAYBACK_LCD_PAGES if camera.catalog.entry['id'] == 'x70-110'
                       else camera._photos['playback']['screens'])
    board = camera.board
    hdmi_runtime = camera.symbols['hdmi_runtime']
    map_setting = camera.symbols['uicom_map_setting_code']

    def profile_value(option):
        return guest_call(board, map_setting, setting, option, 0, 1)

    def key(name):
        if camera.catalog.entry['id'] == 'x70-110':
            camera.press(name, navigation=True, capture=False)
            return
        with camera.guide.action(navigation=True, capture=False):
            try:
                if name == 'play':
                    control = 'playback_button'
                    contacts = camera._contacts()
                    camera.guide.input(control, True, camera._seconds())
                    contacts.press(control, deadline=board.virtual_ticks + 36_000_000)
                    contacts.release(control, deadline=board.virtual_ticks + 36_000_000)
                    camera.guide.input(control, False, camera._seconds())
                else:
                    camera._record_key_contact(name)
            finally:
                camera.input_index = None

    def choose_option(label):
        page = _wait_focalized_ui_page(camera, label, lambda p: p.popup_open)
        for _ in range(page.popup_count):
            if _page_text(page.popup_focused_label.utf8) == label:
                key('ok')
                return _wait_focalized_ui_page(camera, f'{label} applied',
                                               lambda p: not p.popup_open)
            previous = page.popup_focused
            key('down')
            page = _wait_focalized_ui_page(camera, f'next option toward {label}',
                                           lambda p: p.popup_focused != previous)
        raise AssertionError(f'{label} was not offered')

    def select(item):
        with camera._focalized_ui_navigation(capture=False):
            camera.select_menu_item(item)
        key('ok')

    def overlay_pixels():
        frame = board.scanout(0, diagnostics=True)
        plane, = (plane for plane in frame.state['graphics']
                  if plane['layer'] == 1 and plane['channel'] == 3)
        pixels = board.read_memory(int(plane['source'], 0), plane['captured_bytes'])
        alpha = pixels[::4]
        assert sum(value >= 240 for value in alpha) > len(alpha) * 3 // 5, (
            'Unreadable FocalUI overlay', plane)
        return pixels

    def open_picker(*, check_pixels=False):
        with camera._focalized_ui_navigation(capture=False):
            camera.select_menu_item(ref(menu=0x37, key=0xc3))
        if check_pixels:
            camera._capture(allow_selection_change=True)
            before = overlay_pixels()
        key('ok')
        page = _wait_focalized_ui_page(camera, 'Display Aspect choices',
                                       lambda p: p.popup_open, settle=check_pixels)
        assert page.popup_count == 2
        if check_pixels:
            assert overlay_pixels() != before, 'Picker left the HDMI overlay unchanged'
        return page

    def open_playback_menu():
        # The HDMI mode takes effect before stock replaces the LCD-off
        # transition with a Playback scene. Only the latter takes MENU/OK.
        camera.wait_until(lambda: camera.render_probe()['current_page'] in playback_scenes,
                          'Playback display accepts MENU/OK', seconds=10, track_frames=False)
        key('menu')
        _wait_focalized_ui_page(camera, 'FocalUI Playback root', lambda p: p.depth == 1)

    def aspect_is_visible(option):
        frame = board.scanout_main(0)
        if frame is None or frame.rgb.shape != (1080, 1920, 3):
            return False
        # The fixture has a blue middle stripe. A 3:2 picture adds black
        # bars on the sides of the 16:9 HDMI output.
        left, center, right = frame.rgb[540, [48, 960, 1872], 1]
        return center > 80 and (min(left, right) > 80 if option == 0 else max(left, right) < 16)

    with CallTrace(camera, {'native cursor activation': cursor_activation}) as cursor:
        with guide.step('Select Playback Only HDMI output'):
            select('hdmi_rec_behavior_item')
            choose_option('PLAYBACK ONLY')
            camera.return_to_shooting()
            assert camera.word('hdmi_rec_enabled') == 0

        assert len(saved_photos(board, strict=True)) == 1
        with guide.step('Connect the virtual monitor before entering Playback'):
            if hasattr(board, 'set_hdmi_connected'):
                board.set_hdmi_connected(True, source='FocalUI Playback HDMI cable')
            else:
                board.native.hdmi_connection('hdmisink', 'hdmi', True)
                board.native.gpio_input('serial_gpio', 0, 1, False)

        with camera.display_output('hdmi'):
            key('play')
            camera.wait_until(lambda: camera.word(hdmi_runtime + 0x14) == 7,
                              'native HDMI negotiation in Playback', seconds=12, track_frames=False)
            camera.wait_until(lambda: camera.word(output) == 2, 'native HDMI Playback',
                              seconds=12, track_frames=False)
            open_playback_menu()
            with guide.step('Cancel a highlighted ratio without changing Playback'):
                with CallTrace(camera, {'native Playback redraw': redraw}) as trace:
                    page = open_picker(check_pixels=True)
                    previous = page.popup_focused
                    key('down' if previous == 0 else 'up')
                    _wait_focalized_ui_page(camera, 'Other ratio highlighted',
                                           lambda p: p.popup_open and p.popup_focused != previous)
                    key('back')
                    _wait_focalized_ui_page(camera, 'Playback root after cancel',
                                           lambda p: not p.popup_open, settle=True)
                    assert _value(camera, setting) == profile_value(1)
                    assert not trace.calls, trace.report()

            for option, label in enumerate(('16:9', '3:2')):
                expected = profile_value(option)
                with guide.step(f'Apply {label} in FocalUI'):
                    with CallTrace(camera, {'native Playback redraw': redraw}) as trace:
                        open_picker()
                        page = choose_option(label)
                        assert _page_text(page.focused_value) == label
                        saved = _value(camera, setting)
                        assert saved == expected, (label, saved, expected)
                        assert not trace.calls, trace.report()
                        assert camera.focalized_ui_display.owns_display(board)
                        key('back')
                        camera.wait_until(lambda: camera.focalized_ui_menu.closed(board)
                                          and not camera.focalized_ui_display.owns_display(board)
                                          and camera.word(output) == 2
                                          and bool(trace.calls) and aspect_is_visible(option),
                                          'HDMI Playback redraw after closing FocalUI',
                                          seconds=10, track_frames=False)
                        assert sum(trace.calls['start']['native Playback redraw'].values()) == 1
                        assert _value(camera, setting) == expected
                if option == 0:
                    open_playback_menu()
    assert not cursor.calls, cursor.report()


def _monitor_unavailable():
    """Check the prepared board for the display identity the guest reads over DDC."""
    from emulator.viewer import camera_builder
    from emulator.viewer.x70_110 import builder

    target = firmware_id()
    profile = builder.profile() if target == builder.FIRMWARE else camera_builder.profile(target)
    if not any(node['model'].get('kind') == 'hdmi-sink'
               and node['model'].get('options', {}).get('edid')
               for node in profile.devices['nodes']):
        return 'the native HDMI sink has no display identity (EDID)'
    return None


display_aspect.walkthrough_environment = _monitor_unavailable

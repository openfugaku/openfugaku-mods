"""Apply OFF/ON and check the actual global build identity in each UI surface."""
from io import BytesIO
import struct

from fujimod.walkthroughs import option, ref, walkthrough
from tools.walkthroughs.build_overlay import assert_identity_clear, identity_pixels, live_view
from tools.walkthroughs.menu_labels import open_value, select_reference
from tools.walkthroughs import saved_settings


ITEM = ref(menu='build_overlay_item')


def _fraction(pixels, camera, live, side=None):
    import numpy as np
    points, expected, text = identity_pixels(camera, live=live, side=side)
    observed = pixels[points[:, 0], points[:, 1]].astype(int)
    return float((np.abs(observed-expected).max(axis=1) < 5).mean()), points, text


def assert_identity(camera, enabled, *, live=False):
    """Live view shows the word and version at the top left; menus show the full footer."""
    import numpy as np
    from PIL import Image
    pixels = np.asarray(Image.open(BytesIO(camera.capture().png())).convert('RGB'))
    assert pixels.shape == (480, 720, 3), pixels.shape
    if not enabled and not live:
        # A hidden identity has no chosen side: neither end of the help bar shows it.
        for side in (0, 1):
            fraction, points, text = _fraction(pixels, camera, False, side)
            assert fraction < .2, ('Build identity remains visible', side, fraction)
        camera.guide.report.setdefault('build_identity_pixels', []).append(dict(
            enabled=False, live=False, text=text, opaque_ink_points=len(points), matching_fraction=fraction))
        return
    fraction, points, text = _fraction(pixels, camera, live)
    if enabled:
        assert fraction > .98, ('Published build identity is incomplete', live, fraction, text)
        if live:
            # The overlay may have hidden the last menu footer, so check both ends.
            for side in (0, 1):
                footer, _, _ = _fraction(pixels, camera, False, side)
                assert footer < .2, ('Live view still shows the full footer', side, footer)
        else:
            assert_identity_clear(camera, pixels)
    else:
        # A bright scene behind the identity (the X100T 1.11's white sky) can
        # match the white ink by itself. Count only matches that the same
        # points moved off the text, below it, do not also make.
        shifted = np.clip(points + (12, 0), 0, (pixels.shape[0]-1, pixels.shape[1]-1))
        _, expected, _ = identity_pixels(camera, live=live)
        background = float((np.abs(pixels[shifted[:, 0], shifted[:, 1]].astype(int)-expected).max(axis=1) < 5).mean())
        assert fraction - background < .2, ('Build identity remains visible after OFF', fraction, background)
    camera.guide.report.setdefault('build_identity_pixels', []).append(dict(
        enabled=bool(enabled), live=live, text=text, opaque_ink_points=len(points), matching_fraction=fraction))


def _saved(camera, enabled):
    settings = saved_settings.saved(camera)
    if not isinstance(settings, dict):
        return False
    return settings.get('dev_tools', {}).get('build_overlay', False) == bool(enabled)


def _retained_pixels(camera, name):
    # Inspect actual native readback, after capture has completed its frame.
    # Cache header: width/height +8/+12, allocation[2] +24, front +32.
    header = camera.board.read_memory(camera.symbols[name], 36, 0)
    words = struct.unpack('<9I', header)
    width, height, front = words[2], words[3], words[8]
    assert width and height and front in (0, 1), (name, words)
    allocation = words[6 + front]
    assert allocation, (name, words)
    return bytes(camera.board.read_memory(allocation | 0x40000000, width * height * 4, 0))


def _verify(camera, guide, enabled):
    with guide.step('View the Dev Tools menu'):
        assert camera.word('build_overlay_enabled') == enabled
    if camera.focalized_ui_menu is not None and camera.focalized_ui_menu.open(camera.board):
        assert_identity(camera, False)
    else:
        assert_identity(camera, enabled)
    focal_open = camera.focalized_ui_menu is not None and camera.focalized_ui_menu.open(camera.board)
    footer = _retained_pixels(camera, 'note_shown_cache') if enabled and not focal_open else None
    retires_footer = 'x70_compositor_observe_frame_complete' in camera.symbols

    def footer_retired():
        base = camera.symbols['note_shown_cache']
        return not camera.word(base + 24) and not camera.word(base + 28)

    camera.return_to_shooting()
    with guide.step('View the shooting display'):
        assert live_view(camera)
    assert_identity(camera, enabled, live=True)
    if retires_footer:
        camera.wait_until(footer_retired, 'inactive build footer cache retires', seconds=10)
    live = _retained_pixels(camera, 'note_kept_cache') if enabled else None
    camera.wait_until(lambda: _saved(camera, enabled), 'Build overlay preference save', seconds=10)
    camera.press('q', navigation=True)
    camera.wait_until(lambda: camera.menu()['menu_id'] == camera.catalog.grid['menu_code'], 'stock Q menu')
    with guide.step('View the quick menu'):
        assert camera.menu()['menu_id'] == camera.catalog.grid['menu_code']
    stock_q = not (camera.focalized_ui_display is not None
                   and camera.focalized_ui_display.owns_display(camera.board))
    assert_identity(camera, enabled and stock_q)
    if enabled and stock_q:
        current_footer = _retained_pixels(camera, 'note_shown_cache')
        if footer is not None:
            assert current_footer == footer
        footer = current_footer
    camera.half_press_shutter()
    with guide.step('View the shooting menu'):
        # The root's own entry keys belong to this step, so its first stock
        # menu frame is illustrated here instead of falling between steps.
        camera.shooting_menu()
        assert camera.menu()['pointer'] == camera.address('shooting')
    if camera.focalized_ui_menu is not None and camera.focalized_ui_menu.open(camera.board):
        assert_identity(camera, False)
    else:
        assert_identity(camera, enabled)
        if enabled:
            current_footer = _retained_pixels(camera, 'note_shown_cache')
            if footer is not None:
                assert current_footer == footer
            footer = current_footer
    camera.return_to_shooting()
    assert live_view(camera)
    assert_identity(camera, enabled, live=True)
    if enabled:
        if retires_footer:
            camera.wait_until(footer_retired, 'inactive build footer cache retires', seconds=10)
        elif footer is not None:
            assert _retained_pixels(camera, 'note_shown_cache') == footer
        assert _retained_pixels(camera, 'note_kept_cache') == live
        guide.report['retained_identity_bytes'] = dict(footer=len(footer) if footer else 0, live=len(live))


@walkthrough('Hide and restore the global FujiMod build identity', role='hero',
             feature='build_overlay',
             hero=(ITEM, option(ITEM, 'OFF'), option(ITEM, 'ON')))
def toggle(camera, guide):
    for enabled, label in ((1, 'ON'), (0, 'OFF')):
        with guide.step(t'Choose {ITEM.path()}'):
            row = select_reference(camera, ITEM)
        open_value(camera, ITEM, row=row)
        with guide.step(f'Choose {label}'):
            current = camera.menu()['selected_item']['value']
            camera.until('up' if enabled < current else 'down',
                lambda menu: menu['selected_item']['value'] == enabled, 3)
        camera.press('menu')
        camera.verify_option('build_overlay_item', enabled,
            lambda camera, guide: _verify(camera, guide, enabled))

"""Exercise Resize's size choices and JPEG writes with the stock cursor closed."""

from io import BytesIO

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import saved_photos

from .hero import _wait_focalized_ui_page
from .menu_walk import _focus_option, _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _select_row
from .raw_conversion import _capture_raw


def _resize(camera, guide, option, dimensions):
    _capture_raw(camera, guide)
    target = camera.catalog.entry['id']
    review, playback = {'x70-110': (326, 240), 'xe2-411': (324, 238)}[target]
    before = set(saved_photos(camera.board, strict=True))

    def wait_scene(scene, label):
        camera.wait_until(lambda: camera.render_probe()['current_page'] == scene,
                          label, seconds=20, track_frames=False)

    def wait_menu():
        return _wait_focalized_ui_page(camera, 'FocalUI Playback',
                                      lambda page: page.depth == 1 and page.item_count > 0,
                                      settle=True)

    def choose_size(root):
        _select_row(camera, root, 'RESIZE')
        _focus_option(camera, 3, option, 'Resize choices')
        _press_camera_contact(camera, 'ok')
        wait_scene(review, 'Fuji resize image')
        _wait_focalized_ui_page(camera, 'FocalUI Resize',
                               lambda p: p.depth == 2 and p.item_count == 0, settle=True)

    wait_scene(playback, 'settled Playback display')
    with _require_stock_cursor_inactive(camera):
        with guide.step('Preview the selected resize size'):
            _press_camera_contact(camera, 'menu')
            choose_size(wait_menu())
        if option == 0:
            with guide.step('Back cancels without saving'):
                _press_camera_contact(camera, 'back')
                root = wait_menu()
                wait_scene(playback, 'Playback after cancel')
                assert set(saved_photos(camera.board, strict=True)) == before
            with guide.step('Reopen Resize'):
                choose_size(root)
        with guide.step('Save a JPEG at the selected dimensions'):
            _press_camera_contact(camera, 'ok')
            camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                              'one resized JPEG', seconds=40, track_frames=False)
            path, = set(saved_photos(camera.board, strict=True)) - before
            assert set(saved_photos(camera.board, strict=True)) == before | {path}
            with Image.open(BytesIO(camera.card_file(path))) as image:
                assert image.format == 'JPEG' and image.size == dimensions, (image.format, image.size)
            wait_scene(review, 'Resize review after saving')
        with guide.step('Return to FocalUI Playback'):
            _press_camera_contact(camera, 'back')
            wait_menu()
            wait_scene(playback, 'Playback after resizing')


@still_capture_inputs
@needs_linked('MenuResize')
@walkthrough('Resize to M from FocalUI without opening the stock cursor', role='test', feature='focalized_ui')
def resize_medium(camera, guide):
    _resize(camera, guide, 0, (3456, 2304))


@still_capture_inputs
@needs_linked('MenuResize')
@walkthrough('Resize to S from FocalUI without opening the stock cursor', role='test', feature='focalized_ui')
def resize_small(camera, guide):
    _resize(camera, guide, 1, (2496, 1664))


@still_capture_inputs
@needs_linked('MenuResize')
@walkthrough('Resize to the smallest size from FocalUI with the stock cursor closed',
             role='test', feature='focalized_ui')
def resize_vga(camera, guide):
    _resize(camera, guide, 2, (768, 512))

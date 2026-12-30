"""Exercise FocalUI Crop with the native menu cursor closed."""

from fujimod.walkthroughs import walkthrough
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import saved_photos

from .hero import _wait_focalized_ui_page
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _select_row
from .raw_conversion import _capture_raw


@still_capture_inputs
@needs_linked('MenuCrop')
@walkthrough('Crop opens and returns through FocalUI with the stock cursor closed',
             role='test', feature='focalized_ui')
def focal_crop(camera, guide):
    _capture_raw(camera, guide)
    target = camera.catalog.entry['id']
    editor, playback = {'x70-110': (298, 240), 'xe2-411': (296, 238)}[target]
    before = set(saved_photos(camera.board, strict=True))

    def wait_scene(scene, description):
        camera.wait_until(lambda: camera.render_probe()['current_page'] == scene,
                          description, seconds=15, track_frames=False)

    def wait_menu():
        return _wait_focalized_ui_page(camera, 'FocalUI Playback', lambda page:
            page.depth == 1 and page.item_count > 0, settle=True)

    def open_crop(root):
        _select_row(camera, root, 'CROP')
        wait_scene(editor, 'native Crop image')
        _wait_focalized_ui_page(camera, 'FocalUI Crop controls', lambda page:
            page.depth == 2 and page.text(page.title) == 'CROP', settle=True)

    wait_scene(playback, 'settled Playback display')
    with _require_stock_cursor_inactive(camera):
        with guide.step('Open Crop from Playback'):
            _press_camera_contact(camera, 'menu')
            open_crop(wait_menu())
        with guide.step('Cancel Crop'):
            _press_camera_contact(camera, 'back')
            root = wait_menu()
            wait_scene(playback, 'Playback after cancel')
            assert set(saved_photos(camera.board, strict=True)) == before
        with guide.step('Zoom and move the crop'):
            open_crop(root)
            if target == 'x70-110':
                camera.turn_control('command_control', 3)
            else:
                for _ in range(2):
                    _press_camera_contact(camera, 'drive')
            _press_camera_contact(camera, 'right')
        with guide.step('Review the crop'):
            _press_camera_contact(camera, 'ok')
            wait_scene(editor + 1, 'native Crop review')
            _wait_focalized_ui_page(camera, 'FocalUI Crop review', lambda page:
                page.depth == 2 and page.text(page.title) == 'CROP', settle=True)
        with guide.step('Save the cropped JPEG'):
            _press_camera_contact(camera, 'ok')
            camera.wait_until(lambda: len(set(saved_photos(camera.board)) - before) == 1,
                              'one cropped JPEG', seconds=30, track_frames=False)
            path, = set(saved_photos(camera.board, strict=True)) - before
            assert camera.card_file(path).startswith(b'\xff\xd8'), path
            wait_menu()
            wait_scene(playback, 'Playback after save')

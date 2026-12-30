"""Exercise Image Rotate through FocalUI on a disposable card."""

from io import BytesIO

from PIL import Image

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import saved_photos

from .hero import _page_text, _wait_focalized_ui_page
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _select_row
from .raw_conversion import _capture_raw


@still_capture_inputs
@needs_linked('MenuRotate')
@walkthrough('Image Rotate opens and exits with the stock cursor closed',
             role='test', feature='focalized_ui')
def focal_rotate(camera, guide):
    _capture_raw(camera, guide)
    target = camera.catalog.entry['id']
    editor, playback = {'x70-110': (296, 240), 'xe2-411': (294, 238)}[target]
    originals = {path: camera.card_file(path)
                 for path in saved_photos(camera.board, strict=True)}
    assert len(originals) == 1
    executions = []

    class RotateRequests(CallTrace):
        def _hit(self, cpu, routine):
            execution = cpu.reg_read(registers.R0)
            if 0x1b4 <= execution <= 0x1be:
                executions.append(execution)

    def wait_scene(scenes, description):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          description, seconds=18, track_frames=False)

    def playback_menu():
        return _wait_focalized_ui_page(camera, 'FocalUI Playback',
            lambda page: page.depth == 1 and page.item_count > 0, settle=True)

    def open_rotate(page):
        _select_row(camera, page, 'IMAGE ROTATE')
        wait_scene((editor, editor + 1), 'Fuji’s rotation preview')
        _wait_focalized_ui_page(camera, 'FocalUI Image Rotate controls', lambda page:
            page.depth == 2 and page.text(page.title) == 'IMAGE ROTATE', settle=True)
        labels = {'IMAGE ROTATE', 'SAVE', 'CANCEL', 'UP ROTATE LEFT', 'DOWN ROTATE RIGHT'}
        camera.wait_until(lambda: labels <= set(drawn_texts(camera.board, camera.symbols)),
                          'FocalUI rotation footer', seconds=12, track_frames=False)
        assert camera.focalized_ui_display.owns_display(camera.board)
        assert 0x1be in executions, executions

    def orientation(data):
        with Image.open(BytesIO(data)) as image:
            return image.getexif().get(274), image.size

    wait_scene((playback, playback + 4), 'ordinary Playback')
    with _require_stock_cursor_inactive(camera), RotateRequests(camera, {
        'playback_execution': camera.symbols['ui_machine_76_event_dispatch'],
    }):
        with guide.step('Open the FocalUI rotation controls'):
            _press_camera_contact(camera, 'menu')
            open_rotate(playback_menu())

        with guide.step('Cancel rotation and return to the same Playback row'):
            _press_camera_contact(camera, 'back')
            wait_scene((playback, playback + 4), 'Playback after cancel')
            page = playback_menu()
            assert _page_text(page.focused_label.utf8) == 'IMAGE ROTATE'
            assert 0x1b4 in executions, executions
            assert set(saved_photos(camera.board, strict=True)) == set(originals)
            assert all(camera.card_file(path) == data for path, data in originals.items())
        with guide.step('Save the unchanged orientation and return to Playback'):
            executions.clear()
            open_rotate(page)
            _press_camera_contact(camera, 'ok')
            wait_scene((playback, playback + 4), 'Playback after Save')
            assert _page_text(playback_menu().focused_label.utf8) == 'IMAGE ROTATE'
            assert 0x1b7 in executions, executions
            assert set(saved_photos(camera.board, strict=True)) == set(originals)
            assert all(orientation(camera.card_file(path)) == orientation(data)
                       for path, data in originals.items())

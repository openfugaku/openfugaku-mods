"""Use FocalUI to search Playback by the date of the captured photos."""

from io import BytesIO

from PIL import Image

from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardBusy, CardFiles
from tools.focalized_ui.drawn_text import drawn_texts
from tools.photo_files import read_only_photos
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import saved_photos

from .hero import _wait_focalized_ui_page
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _select_row
from .raw_conversion import _capture_raw


@still_capture_inputs
@needs_linked('MenuDateSearch')
@walkthrough('Search Playback by date with the stock cursor closed',
             role='test', feature='focalized_ui')
def date_search(camera, guide):
    _capture_raw(camera, guide, count=2)
    target = camera.catalog.entry['id']
    playback, picker, result = {
        'x70-110': (240, 291, 328),
        'xe2-411': (238, 289, 326),
    }[target]
    photos = set(saved_photos(camera.board, strict=True))
    assert len(photos) == 2
    with Image.open(BytesIO(camera.card_file(sorted(photos)[0]))) as image:
        exif = image.getexif()
        timestamp = exif.get(0x132) or exif.get_ifd(0x8769)[0x9003]
    date = timestamp[:10].replace(':', '.')

    def wait_scene(scenes, description):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          description, seconds=20, track_frames=False)

    def wait_text(*labels):
        camera.wait_until(lambda: set(labels) <= set(drawn_texts(camera.board, camera.symbols)),
                          ', '.join(labels), seconds=15, track_frames=False)

    def wait_choices():
        return _wait_focalized_ui_page(camera, 'Image Search choices',
                                      lambda p: p.depth == 2 and p.item_count > 0, settle=True)

    def wait_picker():
        wait_scene((picker, picker + 1), 'Fuji date picker')
        _wait_focalized_ui_page(camera, 'FocalUI By Date',
                               lambda p: p.depth == 3 and p.item_count == 0, settle=True)
        wait_text('BY DATE', date, 'SEARCH')

    def protected_photos():
        try:
            return read_only_photos(CardFiles.for_board(camera.board).medium()) & photos
        except CardBusy:
            return None

    def protect_choice(index, question):
        _press_camera_contact(camera, 'ok')
        wait_text('ERASE', 'PROTECT', 'SLIDE SHOW', 'EXIT SEARCH')
        _press_camera_contact(camera, 'down')
        _press_camera_contact(camera, 'ok')
        wait_text('FRAME', 'SET ALL', 'RESET ALL')
        for _ in range(index):
            _press_camera_contact(camera, 'down')
        _press_camera_contact(camera, 'ok')
        wait_text(question, 'CANCEL', 'OK')
        _press_camera_contact(camera, 'down')
        _press_camera_contact(camera, 'ok')

    with _require_stock_cursor_inactive(camera):
        wait_scene((playback, playback + 4), 'Playback display')
        _press_camera_contact(camera, 'menu')
        root = _wait_focalized_ui_page(camera, 'FocalUI Playback',
                                      lambda p: p.depth == 1 and p.item_count > 0, settle=True)
        _select_row(camera, root, 'IMAGE SEARCH')
        with guide.step('Choose By Date'):
            _select_row(camera, wait_choices(), 'BY DATE')
            wait_picker()
        with guide.step('View the photos matching the selected date'):
            _press_camera_contact(camera, 'ok')
            wait_scene((result + 1,), 'Fuji filtered Playback')
            wait_text('IMAGE SEARCH', date, 'BACK')
        with guide.step('Dismiss the filtered actions without losing the selected date'):
            _press_camera_contact(camera, 'ok')
            wait_text('ERASE', 'PROTECT', 'SLIDE SHOW', 'EXIT SEARCH')
            _press_camera_contact(camera, 'back')
            wait_text('IMAGE SEARCH', date, 'ACTIONS')
        with guide.step('Return to the FocalUI date picker'):
            _press_camera_contact(camera, 'back')
            wait_picker()
        with guide.step('Return to Image Search choices'):
            _press_camera_contact(camera, 'back')
            wait_choices()
            wait_scene((playback, playback + 4), 'ordinary Playback after closing search')
            assert set(saved_photos(camera.board, strict=True)) == photos
        with guide.step('Use protection and Exit Search on the dated results'):
            _select_row(camera, wait_choices(), 'BY DATE')
            wait_picker()
            _press_camera_contact(camera, 'ok')
            wait_scene((result + 1,), 'dated results')
            wait_text('IMAGE SEARCH', date, 'ACTIONS')
            protect_choice(1, 'PROTECT ALL MATCHING FRAMES?')
            camera.wait_until(lambda: protected_photos() == photos, 'both dated photos protected',
                              seconds=18, track_frames=False)
            wait_scene((result + 1,), 'settled protected results')
            wait_text('IMAGE SEARCH', date, 'ACTIONS')
            protect_choice(2, 'UNPROTECT ALL MATCHING FRAMES?')
            camera.wait_until(lambda: protected_photos() == set(), 'dated protection reset',
                              seconds=18, track_frames=False)
            wait_scene((result + 1,), 'settled unprotected results')
            wait_text('IMAGE SEARCH', date, 'ACTIONS')
            _press_camera_contact(camera, 'ok')
            wait_text('EXIT SEARCH')
            _press_camera_contact(camera, 'up')
            _press_camera_contact(camera, 'ok')
            wait_scene((playback, playback + 4), 'ordinary Playback after Exit Search')
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                              'FocalUI closed after Exit Search', seconds=18, track_frames=False)

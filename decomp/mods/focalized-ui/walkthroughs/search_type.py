"""Exercise FocalUI data-type search with matching and empty results."""

from hashlib import sha256

from fujimod.emulator import registers
from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardBusy, CardFiles
from tools.focalized_ui.drawn_text import drawn_texts
from tools.photo_files import read_only_photos
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.call_trace import CallTrace
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import PhotoInventory, saved_photos

from .hero import _wait_focalized_ui_page
from .menu_walk import FOCUS_SCOPE_ROWS, _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _open_child, _select_row
from .raw_conversion import _capture_raw, _choose_option


@still_capture_inputs
@needs_linked('MenuImageSearchFilter')
@walkthrough('Search by data type with the stock cursor closed',
             role='test', feature='focalized_ui')
def search_type(camera, guide):
    _capture_raw(camera, guide, enter_playback=False)
    raw_photo, = saved_photos(camera.board, strict=True)
    _press_camera_contact(camera, 'menu')
    shooting = _wait_focalized_ui_page(camera, 'Shooting menu',
        lambda page: page.depth == 1 and page.focus == FOCUS_SCOPE_ROWS)
    _select_row(camera, shooting, 'IMAGE QUALITY')
    _choose_option(camera, 'FINE')
    _press_camera_contact(camera, 'back')
    camera.return_to_shooting()
    jpeg = camera.take_photo()
    photos = set(saved_photos(camera.board, strict=True))
    assert len(photos) == 2, photos
    camera.enter_playback(jpeg)

    target = camera.catalog.entry['id']
    playback, result = {'x70-110': (240, 329), 'xe2-411': (238, 327)}[target]

    def displayed_file():
        if target == 'xe2-411':
            record = camera._bound_photo()
            path = record[0] if record else ''
        else:
            record = camera.word(0x01907890)
            raw = camera.board.read_memory(record + 0x20, 64, 0) if record else b''
            path = bytes(raw).split(b'\0', 1)[0].decode('ascii', errors='replace')
        return path.replace('\\', '/').upper().rsplit('.', 1)[0]

    def wait_scene(scenes, description):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          description, seconds=20, track_frames=False)

    def wait_text(*labels):
        camera.wait_until(lambda: set(labels) <= set(drawn_texts(camera.board, camera.symbols)),
                          ', '.join(labels), seconds=15, track_frames=False)

    def wait_picker():
        _wait_focalized_ui_page(camera, 'FocalUI By Type of Data',
                               lambda p: p.depth == 3 and p.item_count == 0)
        wait_text('STILL', 'MOVIE', 'RAW', 'SEARCH')
        wait_scene((playback, playback + 4), 'ordinary Playback behind the picker')
        assert camera.word('ui_u_mode_state') == 2

    predicates = []
    class FilterTrace(CallTrace):
        def _hit(self, cpu, routine):
            predicates.append(cpu.reg_read(registers.R0))

    with _require_stock_cursor_inactive(camera), FilterTrace(camera, {
        'filter': camera.symbols['ui_frame_set_field_f8b4'],
    }):
        with guide.step('Open the data-type picker'):
            _press_camera_contact(camera, 'menu')
            root = _wait_focalized_ui_page(camera, 'FocalUI Playback',
                lambda p: p.depth == 1 and p.item_count > 0, settle=True)
            _select_row(camera, root, 'IMAGE SEARCH')
            categories = _wait_focalized_ui_page(camera, 'Image Search choices',
                lambda p: p.depth == 2 and p.item_count > 0, settle=True)
            _select_row(camera, categories, 'BY TYPE OF DATA')
            wait_picker()
        with guide.step('Find the RAW exposure and exclude the JPEG-only exposure'):
            _press_camera_contact(camera, 'up')
            _press_camera_contact(camera, 'ok')
            wait_scene((result,), 'RAW search results')
            assert predicates == [0x1e], predicates
            wait_text('RAW', 'BACK')
            raw_stem = raw_photo.upper().rsplit('.', 1)[0]
            camera.wait_until(lambda: displayed_file() == raw_stem,
                'the matching RAW exposure bound to Playback', seconds=8, track_frames=False)
            _press_camera_contact(camera, 'back')
            wait_picker()
        with guide.step('Handle a filter with no matching movies'):
            _press_camera_contact(camera, 'up')
            _press_camera_contact(camera, 'ok')
            wait_text('NO MATCHING IMAGES', 'BACK')
            assert predicates == [0x1e, 0x1a], predicates
            _press_camera_contact(camera, 'back')
            wait_picker()
        with guide.step('Return from the picker to Image Search'):
            _press_camera_contact(camera, 'back')
            _wait_focalized_ui_page(camera, 'FocalUI Image Search choices',
                                    lambda p: p.depth == 2 and p.item_count > 0)
            assert set(saved_photos(camera.board, strict=True)) == photos


@still_capture_inputs
@needs_linked('MenuImageSearchFilter')
@walkthrough('Protect and play filtered photos with the stock cursor closed',
             role='test', feature='focalized_ui')
def result_actions(camera, guide):
    _exercise_result_actions(camera, guide, erase=False)


@still_capture_inputs
@needs_linked('MenuImageSearchFilter')
@walkthrough('Erase only filtered photos with the stock cursor closed',
             role='test', feature='focalized_ui')
def result_erase(camera, guide):
    _exercise_result_actions(camera, guide, erase=True)


def _exercise_result_actions(camera, guide, *, erase):
    _capture_raw(camera, guide, count=2, enter_playback=False)
    matches = set(saved_photos(camera.board, strict=True))
    press = lambda key: _press_camera_contact(camera, key)
    press('menu')
    shooting = _wait_focalized_ui_page(camera, 'Shooting menu',
        lambda page: page.depth == 1 and page.focus == FOCUS_SCOPE_ROWS)
    _select_row(camera, shooting, 'IMAGE QUALITY')
    _choose_option(camera, 'FINE')
    press('back')
    camera.return_to_shooting()
    jpeg = camera.take_photo()
    excluded, = set(saved_photos(camera.board, strict=True)) - matches
    assert len(matches) == 2
    card = CardFiles.for_board(camera.board)
    excluded_hash = sha256(card.read(excluded)).digest()
    camera.enter_playback(jpeg)
    playback, result, slide = {'x70-110': (240, 329, 294),
                               'xe2-411': (238, 327, 292)}[camera.catalog.entry['id']]

    def wait_scene(*scenes):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          f'Playback scene in {scenes}', seconds=20, track_frames=False)

    def wait_text(*labels):
        camera.wait_until(lambda: set(labels) <= set(drawn_texts(camera.board, camera.symbols)),
                          ', '.join(labels), seconds=16, track_frames=False)

    def open_raw_results():
        press('menu')
        root = _wait_focalized_ui_page(camera, 'Playback menu',
            lambda p: p.depth == 1 and p.item_count > 0, settle=True)
        categories = _open_child(camera, root, 'IMAGE SEARCH')
        _select_row(camera, categories, 'BY TYPE OF DATA')
        wait_text('STILL', 'MOVIE', 'RAW', 'SEARCH')
        press('up')
        press('ok')
        wait_scene(result)
        wait_text('RAW', 'ACTIONS')

    def open_actions(row):
        wait_scene(result)
        press('ok')
        wait_text('ERASE', 'PROTECT', 'SLIDE SHOW', 'EXIT SEARCH')
        for _ in range(row):
            press('down')
        press('ok')

    def select_confirm(row, prompt, *, cancel=False):
        for _ in range(row):
            press('down')
        press('ok')
        wait_text(prompt, 'CANCEL', 'OK')
        if not cancel:
            press('down')
        press('ok')

    def protect(row, prompt, *, cancel=False):
        open_actions(1)
        wait_text('FRAME', 'SET ALL', 'RESET ALL')
        select_confirm(row, prompt, cancel=cancel)

    def protected():
        try:
            return read_only_photos(card.medium()) & (matches | {excluded})
        except CardBusy:
            return None

    def wait_protected(paths):
        camera.wait_until(lambda: protected() == paths, f'{len(paths)} matching JPEGs protected',
                          seconds=18, track_frames=False)
        wait_scene(result)
        wait_text('RAW', 'ACTIONS')

    with _require_stock_cursor_inactive(camera):
        open_raw_results()
        if erase:
            photos = PhotoInventory(camera.board)
            with guide.step('Erase one matching frame and leave the other match available'):
                open_actions(0)
                wait_text('FRAME', 'ALL FRAMES')
                select_confirm(0, 'ERASE THIS FRAME?')
                camera.wait_until(lambda: len(set(photos.poll()) & matches) == 1,
                                  'one matching photo remains', seconds=20, track_frames=False)
                wait_scene(result)
                wait_text('RAW', 'ACTIONS')
                assert excluded in saved_photos(camera.board, strict=True)

            with guide.step('Erase all remaining matches and preserve the excluded JPEG'):
                open_actions(0)
                wait_text('FRAME', 'ALL FRAMES')
                select_confirm(1, 'ERASE ALL MATCHING FRAMES?')
                camera.wait_until(lambda: set(photos.poll()) == {excluded},
                                  'only the excluded JPEG remains', seconds=20, track_frames=False)
                assert sha256(card.read(excluded)).digest() == excluded_hash
                press('back')
                wait_scene(playback, playback + 4)
                wait_text('STILL', 'MOVIE', 'RAW', 'SEARCH')
            return

        with guide.step('Cancel protection, then set and reset protection for the filtered photos'):
            protect(1, 'PROTECT ALL MATCHING FRAMES?', cancel=True)
            wait_text('FRAME', 'SET ALL', 'RESET ALL')
            press('back')
            wait_text('EXIT SEARCH')
            press('back')
            wait_text('RAW', 'ACTIONS')
            assert protected() == set()
            protect(1, 'PROTECT ALL MATCHING FRAMES?')
            wait_protected(matches)
            protect(2, 'UNPROTECT ALL MATCHING FRAMES?')
            wait_protected(set())

        with guide.step('Protect just the displayed matching frame'):
            protect(0, 'CHANGE FRAME PROTECTION?')
            camera.wait_until(lambda: bool(protected()) and len(protected()) == 1,
                              'one protected frame', seconds=18, track_frames=False)
            assert protected() <= matches
            wait_text('RAW', 'ACTIONS')
            protect(2, 'UNPROTECT ALL MATCHING FRAMES?')
            wait_protected(set())

        with guide.step('Start and stop Fuji’s slide show inside the filter'):
            open_actions(2)
            wait_text('MULTIPLE')
            press('up')
            press('ok')
            wait_scene(slide, slide + 1)
            wait_text('STOP')
            press('back')
            wait_scene(result)
            wait_text('RAW', 'ACTIONS')

        with guide.step('Exit Search returns to ordinary Playback'):
            open_actions(3)
            wait_scene(playback, playback + 4)
            camera.wait_until(lambda: camera.focalized_ui_menu.closed(camera.board),
                              'FocalUI closed after Exit Search', seconds=16, track_frames=False)

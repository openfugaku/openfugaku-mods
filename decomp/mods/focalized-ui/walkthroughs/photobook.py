"""Check photobook selection and writeback through FocalUI."""

from hashlib import sha256
from pathlib import PurePosixPath

from fujimod.walkthroughs import walkthrough
from tools.emulator.prepare.card import CardBusy, CardFiles, InvalidFile
from tools.focalized_ui.drawn_text import drawn_texts
from tools.walkthroughs.applicability import needs_linked
from tools.walkthroughs.fixtures import still_capture_inputs
from tools.walkthroughs.photos import saved_photos

from .hero import _wait_focalized_ui_page
from .menu_walk import _press_camera_contact, _require_stock_cursor_inactive
from .pc_save import _open_child, _select_row
from .raw_conversion import _capture_raw, _choose_option


@still_capture_inputs
@needs_linked('MenuPhotobook')
@walkthrough('Make photobooks without opening the stock cursor',
             role='test', feature='focalized_ui')
def photobook(camera, guide):
    _capture_raw(camera, guide, count=2)
    catalog = camera.catalog.entry['id']
    playback, chooser, date_picker = {'x70-110': (240, 331, 291),
                                      'xe2-411': (238, 329, 289)}[catalog]
    card = CardFiles.for_board(camera.board)
    photo_paths = {path for path in saved_photos(camera.board, strict=True)
                   if path.upper().endswith('.JPG')}
    photos = {PurePosixPath(path).name.encode('ascii') for path in photo_paths}
    assert len(photos) == 2, photos

    def press(key):
        _press_camera_contact(camera, key)

    def wait_scene(*scenes):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          f'playback scene in {scenes}', seconds=18, track_frames=False)

    def wait_text(*labels):
        camera.wait_until(lambda: set(labels).issubset(drawn_texts(camera.board, camera.symbols)),
                          ', '.join(labels), seconds=18, track_frames=False)
        assert camera.focalized_ui_display.owns_display(camera.board)

    def marker():
        try:
            return card.read('C:/MISC/AUTXFER.MRK')
        except (CardBusy, InvalidFile):
            return None

    def book_photos(contents, slot):
        if not contents:
            return set()
        pid = f'PMT PID = {slot:03d}'.encode('ascii')
        return {name for job in contents.split(b'[JOB]')[1:]
                if pid in job.splitlines() for name in photos if name in job}

    def cover(contents, slot):
        if not contents:
            return None
        pid = f'PMT PID = {slot:03d}'.encode('ascii')
        for job in contents.split(b'[JOB]')[1:]:
            if pid in job.splitlines():
                return next((line.rsplit(b'/', 1)[-1].rstrip(b'"') for line in job.splitlines()
                             if line.startswith(b'IMG SRC = ')), None)
        return None

    def await_book(slot, count):
        camera.wait_until(lambda: len(book_photos(marker(), slot)) == count,
                          f'book {slot} contains {count} photo(s)', seconds=18,
                          track_frames=False)

    def open_book(list_page, slot):
        actions = _open_child(camera, list_page, f'BOOK{slot}')
        _select_row(camera, actions, 'SELECT FROM ALL')
        wait_scene(chooser, chooser + 1)
        wait_text(f'BOOK {slot}', 'OPTIONS', 'DONE', '0 SELECTED', 'UP SELECT', 'DOWN COVER')

    def back_to_actions():
        wait_scene(playback, playback + 4)
        _wait_focalized_ui_page(camera, 'FocalUI book actions', lambda p: p.depth == 3,
                               settle=True)

    wait_scene(playback, playback + 4)
    with _require_stock_cursor_inactive(camera):
        press('menu')
        root = _wait_focalized_ui_page(camera, 'FocalUI Playback menu',
                                      lambda p: p.depth == 1, settle=True)
        book_list = _open_child(camera, root, 'PHOTOBOOK ASSIST')
        with guide.step('Add one photo to Book 1'):
            open_book(book_list, 1)
            press('up')
            await_book(1, 1)
            wait_text('1 SELECTED')
        with guide.step('Complete Book 1 through FocalUI'):
            press('menu')
            wait_text('SELECT ALL', 'COMPLETE PHOTOBOOK')
            press('down')
            press('menu')
            back_to_actions()
        first = marker()
        assert len(book_photos(first, 1)) == 1
        press('back')
        book_list = _wait_focalized_ui_page(camera, 'FocalUI book list',
                                            lambda p: p.depth == 2)
        with guide.step('Cancel Select All for Book 6'):
            open_book(book_list, 6)
            press('menu')
            wait_text('SELECT ALL', 'COMPLETE PHOTOBOOK')
            press('menu')
            wait_text('SELECT ALL PHOTOS?', 'CANCEL')
            press('back')
            wait_text('SELECT ALL', 'COMPLETE PHOTOBOOK')
            assert marker() == first
        with guide.step('Add all photos to Book 6'):
            press('menu')
            wait_text('SELECT ALL PHOTOS?', 'CANCEL')
            press('down')
            press('menu')
            await_book(6, 2)
            wait_scene(chooser + 1)
            wait_text('OPTIONS', 'DONE', '2 SELECTED')
        with guide.step('Back returns to the selected book in FocalUI'):
            press('back')
            back_to_actions()
            assert book_photos(marker(), 1) == book_photos(first, 1)
            assert book_photos(marker(), 6) == photos

        press('back')
        book_list = _wait_focalized_ui_page(camera, 'FocalUI book list',
                                            lambda p: p.depth == 2)
        actions = _open_child(camera, book_list, 'BOOK2')
        filters = _open_child(camera, actions, 'SELECT BY IMAGE SEARCH')

        def open_dates():
            _select_row(camera, filters, 'BY DATE')
            wait_scene(date_picker, date_picker + 1)
            wait_text('BY DATE', 'SEARCH', 'BACK')

        def back_to_filters():
            press('back')
            wait_scene(playback, playback + 4)
            _wait_focalized_ui_page(camera, 'FocalUI Photobook search filters',
                                   lambda p: p.depth == filters.depth, settle=True)

        before_dates = marker()
        with guide.step('Back closes the date picker before selecting a date'):
            open_dates()
            back_to_filters()
            assert marker() == before_dates
        with guide.step('Choose a date and add a photo to Book 2'):
            open_dates()
            press('ok')
            wait_scene(chooser, chooser + 1)
            wait_text('BOOK 2', 'OPTIONS', 'BACK', '0 SELECTED')
            press('up')
            await_book(2, 1)
            wait_text('1 SELECTED')
        with guide.step('Select a second photo and set it as the front cover'):
            assert cover(marker(), 2) == max(photos)
            press('left')
            press('up')
            await_book(2, 2)
            wait_text('2 SELECTED')
            press('down')
            camera.wait_until(lambda: cover(marker(), 2) == min(photos),
                              'earlier photo is the Book 2 cover', seconds=18, track_frames=False)
        with guide.step('Back returns through the date picker and keeps the book'):
            selected = marker()
            press('back')
            wait_scene(date_picker, date_picker + 1)
            wait_text('BY DATE', 'SEARCH', 'BACK')
            back_to_filters()
            assert marker() == selected
            assert book_photos(selected, 1) == book_photos(before_dates, 1)
            assert book_photos(selected, 2) == photos
            assert cover(selected, 2) == min(photos)
            assert book_photos(selected, 6) == photos

        press('back')
        _wait_focalized_ui_page(camera, 'Book 2 actions', lambda p: p.depth == 3)
        press('back')

        def preview_book(count=2):
            books = _wait_focalized_ui_page(camera, 'FocalUI book list',
                                            lambda p: p.depth == 2, settle=True)
            _select_row(camera, books, 'BOOK2')
            wait_scene(chooser - 1)
            wait_text('BOOK 2', f'{count} SELECTED', 'OPTIONS', 'BACK')

        with guide.step('Preview the saved book and return to the book list'):
            preview_book()
            press('right')
            press('back')
            wait_scene(playback, playback + 4)
            _wait_focalized_ui_page(camera, 'FocalUI book list', lambda p: p.depth == 2,
                                   settle=True)
            assert marker() == selected

        with guide.step('Edit the saved book from FocalUI'):
            preview_book()
            press('menu')
            wait_text('EDIT')
            press('menu')
            wait_scene(playback, playback + 4)
            actions = _wait_focalized_ui_page(camera, 'FocalUI edit choices',
                                              lambda p: p.depth == 3 and p.item_count == 2,
                                              settle=True)
            assert marker() == selected
            _select_row(camera, actions, 'SELECT FROM ALL')
            wait_scene(chooser, chooser + 1)
            wait_text('BOOK 2', '2 SELECTED', 'OPTIONS', 'DONE')
            press('up')
            await_book(2, 1)
            wait_text('1 SELECTED')
            press('back')
            back_to_actions()

        press('back')
        edited = marker()
        original_jpegs = {path: sha256(card.read(path)).digest() for path in photo_paths}
        with guide.step('Cancel erase and retain the saved book'):
            preview_book(count=1)
            press('menu')
            wait_text('EDIT', 'ERASE')
            press('down')
            press('menu')
            wait_text('ERASE THIS BOOK?', 'CANCEL', 'ERASE')
            press('menu')
            wait_text('EDIT', 'ERASE')
            assert marker() == edited

        with guide.step('Erase only the selected book'):
            press('down')
            press('menu')
            wait_text('ERASE THIS BOOK?', 'CANCEL', 'ERASE')
            press('down')
            press('menu')
            wait_scene(playback, playback + 4)
            books = _wait_focalized_ui_page(camera, 'FocalUI book list',
                                            lambda p: p.depth == 2, settle=True)
            remaining = marker()
            assert not book_photos(remaining, 2)
            assert book_photos(remaining, 1) == book_photos(edited, 1)
            assert book_photos(remaining, 6) == book_photos(edited, 6)
            assert {path: sha256(card.read(path)).digest() for path in photo_paths} == original_jpegs
            _open_child(camera, books, 'BOOK2')


@still_capture_inputs
@needs_linked('MenuPhotobook', 'MenuImageSearchFilter')
@walkthrough('Filter and save a photobook without activating the stock cursor',
             role='test', feature='focalized_ui')
def metadata_filter(camera, guide):
    _capture_raw(camera, guide, enter_playback=False)
    raw_photo, = saved_photos(camera.board, strict=True)
    _press_camera_contact(camera, 'menu')
    shooting = _wait_focalized_ui_page(camera, 'FocalUI Shooting menu',
                                      lambda p: p.depth == 1 and p.item_count > 0)
    _select_row(camera, shooting, 'IMAGE QUALITY')
    _choose_option(camera, 'FINE')
    _press_camera_contact(camera, 'back')
    camera.return_to_shooting()
    jpeg = camera.take_photo()
    originals = set(saved_photos(camera.board, strict=True))
    assert len(originals) == 2, originals
    card = CardFiles.for_board(camera.board)
    original_hashes = {path: sha256(card.read(path)).digest() for path in originals}
    raw_name = PurePosixPath(raw_photo).name.encode('ascii')
    camera.enter_playback(jpeg)
    playback, chooser = {'x70-110': (240, 331), 'xe2-411': (238, 329)}[camera.catalog.entry['id']]

    def press(key):
        _press_camera_contact(camera, key)

    def wait_text(*labels):
        camera.wait_until(lambda: set(labels) <= set(drawn_texts(camera.board, camera.symbols)),
                          ', '.join(labels), seconds=18, track_frames=False)
        assert camera.focalized_ui_display.owns_display(camera.board)

    def wait_scene(*scenes):
        camera.wait_until(lambda: camera.render_probe()['current_page'] in scenes,
                          f'Playback scene in {scenes}', seconds=18, track_frames=False)

    def wait_picker():
        wait_scene(playback, playback + 4)
        wait_text('STILL', 'MOVIE', 'RAW', 'SEARCH')

    def marker():
        try:
            return card.read('C:/MISC/AUTXFER.MRK')
        except (CardBusy, InvalidFile):
            return None

    with _require_stock_cursor_inactive(camera):
        with guide.step('Open the FocalUI data-type picker for Book 6'):
            press('menu')
            root = _wait_focalized_ui_page(camera, 'FocalUI Playback menu',
                                          lambda p: p.depth == 1, settle=True)
            books = _open_child(camera, root, 'PHOTOBOOK ASSIST')
            book = _open_child(camera, books, 'BOOK6')
            filters = _open_child(camera, book, 'SELECT BY IMAGE SEARCH')
            _select_row(camera, filters, 'BY TYPE OF DATA')
            wait_picker()

        with guide.step('An empty Movie search returns to the book picker'):
            before = marker()
            press('down')
            press('ok')
            wait_text('NO MATCHING IMAGES', 'BACK')
            press('back')
            wait_picker()
            assert marker() == before

        with guide.step('Back from the filtered chooser preserves Book 6 and the filter choice'):
            press('down')
            press('ok')
            wait_scene(chooser, chooser + 1)
            wait_text('BOOK 6', '0 SELECTED', 'OPTIONS', 'BACK')
            press('back')
            wait_picker()
            assert marker() == before

        with guide.step('Select all matching photos and complete Book 6'):
            press('ok')
            wait_scene(chooser, chooser + 1)
            wait_text('BOOK 6', '0 SELECTED', 'OPTIONS')
            press('menu')
            wait_text('SELECT ALL', 'COMPLETE PHOTOBOOK')
            press('menu')
            wait_text('SELECT ALL PHOTOS?', 'CANCEL')
            press('down')
            press('menu')
            wait_text('1 SELECTED', 'OPTIONS')
            press('menu')
            wait_text('SELECT ALL', 'COMPLETE PHOTOBOOK')
            press('down')
            press('menu')
            wait_scene(playback, playback + 4)
            _wait_focalized_ui_page(camera, 'Book 6 search categories',
                                    lambda p: p.depth == filters.depth and p.item_count > 0,
                                    settle=True)
            contents = marker()
            assert contents is not None
            job, = contents.split(b'[JOB]')[1:]
            assert b'PMT PID = 006' in job.splitlines()
            sources = {line.rsplit(b'/', 1)[-1].rstrip(b'"') for line in job.splitlines()
                       if line.startswith(b'IMG SRC = ')}
            assert sources == {raw_name}, sources
            assert {path: sha256(card.read(path)).digest() for path in originals} == original_hashes
